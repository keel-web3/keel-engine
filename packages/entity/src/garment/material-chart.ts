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

/** Spread load over a packed strip, keeping both end seams fixed. Interpolate
 * along the contact contour rather than cutting across the knee. Reuse the
 * workspace across rows and poses. Coordinates are packed xyz, offset in floats. */
export function panelTension(segments:number){
  if(!Number.isInteger(segments)||segments<2)throw new RangeError("Invalid strip length");
  const arc=new Float64Array(segments+1),source=new Float32Array(3*arc.length);
  return (xyz:Float32Array,offset:number,strength:number)=>{
    if(!(strength>0))return;
    const weight=Math.min(1,strength);
    let length=0;
    for(let k=0;k<source.length;k++)source[k]=xyz[offset+k]!;
    for(let i=1;i<=segments;i++){
      const k=i*3;
      const x=source[k]!-source[k-3]!,y=source[k+1]!-source[k-2]!,z=source[k+2]!-source[k-1]!;
      length+=Math.sqrt(x*x+y*y+z*z);
      arc[i]=length;
    }
    if(length<1e-8)return;
    const step=length/segments;
    let j=0;
    for(let i=1;i<segments;i++){
      const target=arc[i]!*(1-weight)+i*step*weight;
      while(j<segments-1&&arc[j+1]!<=target)j++;
      const t=(target-arc[j]!)/Math.max(1e-12,arc[j+1]!-arc[j]!);
      for(let d=0;d<3;d++){
        const b=j*3+d;
        xyz[offset+i*3+d]=source[b]!+(source[b+3]!-source[b]!)*t;
      }
    }
  };
}
