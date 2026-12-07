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

/** Named contact rules can be shared by a grip pattern, then replaced by an
 * object- or seed-specific rule with the same ID. */
export interface GripContactRule {
  readonly id: string;
  readonly part: string;
  readonly surface: string;
  /** Maximum acceptable depth, in metres. */
  readonly penetration: number;
  /** Maximum separation of a contact patch from the surface. Omit for clearance only. */
  readonly gap?: number;
  readonly weight?: number;
}

export function layerGripContacts(...layers: readonly (readonly GripContactRule[])[]): GripContactRule[] {
  const byId = new Map<string, GripContactRule>();
  for (const layer of layers) for (const rule of layer) byId.set(rule.id, rule);
  return [...byId.values()];
}

/** Measure a whole patch at once. Every point respects penetration, while
 * contact only requires the nearest point on the prescribed patch to touch.
 * A missing patch never counts as evidence of contact or clearance.
 */
export function scoreGripContacts(
  rules: readonly GripContactRule[],
  distances: (part: string, surface: string) => readonly number[] | undefined,
) {
  let cost = 0;
  const contacts = rules.map(rule => {
    const samples = distances(rule.part, rule.surface);
    if (!samples?.length || !samples.every(Number.isFinite)) {
      cost = Infinity;
      return { id: rule.id, ok: false };
    }
    const nearest = Math.min(...samples);
    const penetration = Math.max(0, -nearest - rule.penetration);
    const gap = rule.gap === undefined ? 0 : Math.max(0, nearest - rule.gap);
    cost += (penetration * penetration + gap * gap) * (rule.weight ?? 1);
    return { id: rule.id, ok: penetration === 0 && gap === 0, nearest, penetration, gap };
  });
  return { ok: contacts.every(contact => contact.ok), cost, contacts };
}
