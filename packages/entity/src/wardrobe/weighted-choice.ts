export interface WeightedRecipeChoice<T> {
  readonly value: T;
  /** Relative likelihood. Zero excludes a recipe from this context. */
  readonly weight: number;
}

/**
 * Select a compatible recipe using a supplied, deterministic roll in [0, 1).
 * Every positive row remains reachable, including deliberate rare exceptions.
 * Use a separate choice stream for each slot to isolate unrelated recipe edits.
 */
export function selectWeightedRecipe<T>(options: readonly WeightedRecipeChoice<T>[], roll: number): T {
  if (!(roll >= 0 && roll < 1)) throw new RangeError("Recipe roll must be in [0, 1)");
  let total = 0;
  for (const { weight } of options) {
    if (!(weight >= 0 && Number.isFinite(weight))) throw new RangeError("Recipe weight must be finite and non-negative");
    total += weight;
  }
  if (!(total > 0 && Number.isFinite(total))) throw new RangeError("Recipe context has no valid weighted pool");
  const target = roll * total;
  let cumulative = 0;
  let last: WeightedRecipeChoice<T> | undefined;
  for (const option of options) {
    if (option.weight === 0) continue;
    last = option;
    cumulative += option.weight;
    if (target < cumulative) return option.value;
  }
  // Floating point can round a target directly to the final cumulative weight.
  return last!.value;
}
