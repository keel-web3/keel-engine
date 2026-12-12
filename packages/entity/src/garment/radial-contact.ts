/** Cross-sections of a real worn mesh, for contact around a named collar axis. */
export function buildRadialContact(
  positions: ArrayLike<number>, indices: ArrayLike<number>,
  { axisZ, bottom, top, rows = 44, sectors = 64 }: {
    readonly axisZ: number; readonly bottom: number; readonly top: number; readonly rows?: number; readonly sectors?: number;
  },
) {
  if (!(top > bottom) || rows < 2 || sectors < 8 || !Number.isInteger(rows) || !Number.isInteger(sectors)) {
    throw new RangeError("Invalid radial contact grid");
  }
  const heights = new Float64Array(rows*sectors);
  const angle = 2*Math.PI/sectors, dy = (top-bottom)/(rows-1);
  const rays = Array.from({length:sectors},(_,i)=>[Math.sin(i*angle),Math.cos(i*angle)] as const);
  for(let i=0;i+2<indices.length;i+=3){
    const a=indices[i]!*3,b=indices[i+1]!*3,c=indices[i+2]!*3;
    const lo=Math.max(0,Math.ceil((Math.min(positions[a+1]!,positions[b+1]!,positions[c+1]!)-bottom)/dy));
    const hi=Math.min(rows-1,Math.floor((Math.max(positions[a+1]!,positions[b+1]!,positions[c+1]!)-bottom)/dy));
    if(hi<lo)continue;
    for(let row=lo;row<=hi;row++){
      const y=bottom+row*dy, points:number[]=[];
      for(const [u,v] of [[a,b],[b,c],[c,a]] as const){
        const ay=positions[u+1]!,by=positions[v+1]!;
        if((ay<=y)===(by<=y))continue;
        const f=(y-ay)/(by-ay);
        points.push(positions[u]!+(positions[v]!-positions[u]!)*f, positions[u+2]!+(positions[v+2]!-positions[u+2]!)*f-axisZ);
      }
      if(points.length!==4)continue;
      const [x,z,bx,bz]=points, dx=bx!-x!,dz=bz!-z!;
      for(let sector=0;sector<sectors;sector++){
        const [rx,rz]=rays[sector]!, det=rx*dz-rz*dx;
        if(Math.abs(det)<1e-10)continue;
        const t=(x!*rz-z!*rx)/det;
        if(t< -1e-7 || t>1+1e-7)continue;
        const r=(x!*dz-z!*dx)/det, index=row*sectors+sector;
        if(r>heights[index]!)heights[index]=r;
      }
    }
  }
  return function radiusAt(x:number,y:number,z:number): number | undefined {
    const row=(y-bottom)/dy;
    if(row<0 || row>rows-1)return undefined;
    const a=Math.atan2(x,z-axisZ)/angle, column=a<0?a+sectors:a;
    const i=Math.floor(column)%sectors, j=(i+1)%sectors, r=Math.min(rows-2,Math.floor(row));
    const p=heights[r*sectors+i]!,q=heights[r*sectors+j]!,u=heights[(r+1)*sectors+i]!,v=heights[(r+1)*sectors+j]!;
    if(Math.min(p,q,u,v)<=0)return undefined;
    const tx=column-Math.floor(column), ty=row-r;
    return (p+(q-p)*tx)*(1-ty)+(u+(v-u)*tx)*ty;
  };
}

/** Contact shell for a sewn edge or tubular trim. The centres come from the
 * same rendered profile that makes the band. Each angular sample owns a
 * radius/height section of the ribbon, with wraparound interpolation. */
export function buildRadialRibbonContact(
  profile: ArrayLike<number>, sectors: number, rows: number, axisZ: number, thicknessM: number, coveredDepthM = 0,
) {
  if (sectors < 8 || rows < 2 || profile.length !== sectors*rows*2 || !(thicknessM > 0)) {
    throw new RangeError("Invalid radial ribbon contact");
  }
  const angleScale = sectors/(2*Math.PI);
  const section = (x:number,y:number,z:number, heightOnly: boolean):number => {
    const a = Math.atan2(x,z-axisZ)*angleScale;
    const sector = Math.floor(a), t = a-sector;
    const i = ((sector+sectors)%sectors)*rows*2, j = (i+rows*2)%profile.length;
    const radial = Math.hypot(x,z-axisZ);
    let r = profile[i]!+(profile[j]!-profile[i]!)*t;
    let h = profile[i+1]!+(profile[j+1]!-profile[i+1]!)*t;
    let distance = Infinity, height = -Infinity;
    for(let k=2;k<rows*2;k+=2) {
      const rr = profile[i+k]!+(profile[j+k]!-profile[i+k]!)*t;
      const hh = profile[i+k+1]!+(profile[j+k+1]!-profile[i+k+1]!)*t;
      const dr=rr-r, dh=hh-h, d=dr*dr+dh*dh;
      const u=d>0?Math.max(0,Math.min(1,((radial-r)*dr+(y-h)*dh)/d)):0;
      distance=Math.min(distance,(radial-r-u*dr)**2+(y-h-u*dh)**2);
      if(radial>=Math.min(r,rr) && radial<=Math.max(r,rr)) {
        height=Math.max(height,Math.abs(dr)>1e-8?h+(radial-r)*dh/dr:Math.max(h,hh));
      }
      r=rr;h=hh;
    }
    if(heightOnly)return height+thicknessM/2;
    const ribbon = Math.sqrt(distance)-thicknessM/2;
    if (coveredDepthM <= 0) return ribbon;
    // Let an over-layer rest across a snug folded edge instead of
    // entering the under-layer through the space between seam and body.
    // The exclusion ends at the last row of the actual radius profile.
    const covered = Math.max(radial-r,y-h,h-coveredDepthM-y);
    return Math.min(ribbon,covered);
  };
  return Object.assign((x:number,y:number,z:number)=>section(x,y,z,false),{
    heightAt: (x:number,z:number)=>section(x,0,z,true),
  });
}

/** Conservative coverage for a local join. Adjacent rays must all hit a
 * nearby opaque over-layer, so a missing panel or an edge keeps the join active.
 * All inputs use the fitted garment's bind space and metres. */
export function coveredByRadialLayer(
  radiusAt: (x: number, y: number, z: number) => number | undefined,
  [x, y, z]: readonly [number, number, number],
  { axisZ, marginM, maxGapM }: { axisZ: number; marginM: number; maxGapM: number },
): boolean {
  const dz = z - axisZ, radius = Math.hypot(x, dz);
  if (radius < 1e-6) return false;
  const sx = dz / radius * marginM, sz = -x / radius * marginM;
  return [[x, y, z], [x, y - marginM, z], [x, y + marginM, z],
    [x + sx, y, z + sz], [x - sx, y, z - sz]].every(([a, b, c]) => {
    const hit = radiusAt(a!, b!, c!);
    if (hit === undefined) return false;
    const clearance = hit - Math.hypot(a!, c! - axisZ);
    return clearance >= marginM && clearance <= maxGapM;
  });
}
