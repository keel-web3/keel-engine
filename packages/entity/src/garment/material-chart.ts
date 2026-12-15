/** Packed cloth coordinates in the fitted mesh frame. Capture before
 * posing, once per topology. Interpolate with the surface so a print
 * follows the same material points under stretch, shear and bending.
 * W stores the original facing for front/back artwork masks. */
export function bindMaterialChart(xyz:ArrayLike<number>, normals?:ArrayLike<number>){
  if(xyz.length%3 || (normals && normals.length!==xyz.length))
    throw new RangeError("Expected matching packed xyz cloth attributes");
  const chart=new Float32Array(xyz.length/3*4);
  for(let i=0,j=0;i<xyz.length;i+=3,j+=4){
    chart[j]=xyz[i]!;
    chart[j+1]=xyz[i+1]!;
    chart[j+2]=xyz[i+2]!;
    chart[j+3]=normals?.[i+2]??1;
  }
  return chart;
}

/**
 * Remaining radial ease (metres) on a fitted panel ray. A moving support
 * consumes slack before it stretches the panel. The rational response keeps
 * the outer radius monotone at a fold, with unit slope once taut. Apply this
 * only to authored fullness, never to body clearance or seam allowance.
 * The caller supplies excess over the resting support, after pose weighting.
 */
export function remainingPanelEase(ease:number, extension:number, compliance:number){
  if(ease<=0 || extension<=0)return ease;
  const give=Math.max(0,Math.min(1,compliance));
  return ease*(1-(1-give)*extension/(ease+extension));
}
