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
