export interface FitRangeSample {
  readonly tick: number;
  readonly value: number;
}
export type FitRange = readonly [min: number, max: number];

export interface FitRangeOptions {
  /** Measurement allowance in the same units as value. Measure this separately. */
  readonly allowance: number;
  /** Physical or authored travel from the part's approved stops. */
  readonly hardRange: FitRange;
}

function checkSamples(samples: readonly FitRangeSample[], label: string) {
  let last = -1;
  for (const sample of samples) {
    if (!Number.isSafeInteger(sample.tick) || sample.tick <= last || !Number.isFinite(sample.value)) {
      throw new RangeError(`Invalid or unordered ${label} sample at tick ${sample.tick}`);
    }
    last = sample.tick;
  }
}

function extent(samples: readonly FitRangeSample[]): FitRange {
  let min = Infinity, max = -Infinity;
  for (const { value } of samples) {
    min = Math.min(min, value);
    max = Math.max(max, value);
  }
  return [min, max];
}

function violations(samples: readonly FitRangeSample[], [min, max]: FitRange) {
  return samples.flatMap(sample => {
    const excess = Math.max(min - sample.value, sample.value - max);
    return excess > 0 ? [{ ...sample, excess }] : [];
  });
}

/** Propose a range from an approved reference. Holdout motion verifies it without widening it. */
export function calibrateFitRange(
  reference: readonly FitRangeSample[], holdout: readonly FitRangeSample[], { allowance, hardRange }: FitRangeOptions,
) {
  if (reference.length < 2 || !holdout.length) throw new RangeError("Supply an approved reference and a separate validation take");
  const [hardMin, hardMax] = hardRange;
  if (!hardRange.every(Number.isFinite) || hardMin >= hardMax || !Number.isFinite(allowance) || allowance < 0) {
    throw new RangeError("Invalid hard range or measurement allowance");
  }
  checkSamples(reference, "reference");
  checkSamples(holdout, "validation");
  const observed = extent(reference);
  const referenceViolations = violations(reference, hardRange);
  // A bad reference is evidence to review. It cannot widen the specified stops.
  const proposed: FitRange | null = referenceViolations.length ? null
    : [Math.max(hardMin, observed[0] - allowance), Math.min(hardMax, observed[1] + allowance)];
  const validationViolations = violations(holdout, proposed ?? hardRange);
  return { ok: proposed !== null && validationViolations.length === 0, observed, proposed,
    hardRange, allowance, referenceViolations, validationViolations };
}
