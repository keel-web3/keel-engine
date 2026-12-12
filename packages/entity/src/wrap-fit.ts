/** Fit limits for an accessory wrapped around a measured section, in metres. */
export interface WrapFitRecipe {
  readonly padding?: number;
  readonly minInner?: number;
  readonly maxInner?: number;
}

export function fitWrap(radius:number,recipe?:WrapFitRecipe) {
  const v=recipe?.padding;
  const padding=typeof v==="number"&&Number.isFinite(v)?Math.max(0,Math.min(.012,v)):0;
  const inner=radius+padding;
  return {padding,inner,fits:inner>=(recipe?.minInner??0)&&inner<=(recipe?.maxInner??Infinity)};
}
