import type { FlexibleLineWorld } from "../flexible-line.ts";

export interface PinnedFabricOptions {
  readonly world: FlexibleLineWorld;
  /** 0 at a sewn or anchored vertex, 1 at a free vertex. */
  readonly mobility: ArrayLike<number>;
  readonly shell?: (x: number, y: number, z: number) => number;
  readonly clearanceM: number;
  /** Per-edge positional stiffness, independent of the motion cap. */
  readonly stiffness: number;
  readonly maxTravelM: number;
  readonly steps?: number;
}

interface Edge { readonly a: number; readonly b: number; readonly rest: number }

/** Deterministic fit of a fabric panel at rest. Positions and gravity share a frame. */
export function settlePinnedFabric(
  positions: Float32Array | Float64Array, triangles: ArrayLike<number>, options: PinnedFabricOptions,
) {
  const { mobility, world, shell, clearanceM, stiffness, maxTravelM, steps = 10 } = options;
  if (positions.length % 3 || triangles.length % 3 || mobility.length !== positions.length/3
      || !Number.isInteger(steps) || steps < 1 || steps > 120
      || !world.gravity.every(Number.isFinite) || !Number.isFinite(maxTravelM) || maxTravelM < 0
      || !Number.isFinite(clearanceM) || clearanceM<0 || !Number.isFinite(stiffness) || stiffness<0 || stiffness>1) {
    throw new RangeError("Invalid pinned fabric panel");
  }
  const count=mobility.length, bind=Float64Array.from(positions), previous=bind.slice();
  const edges: Edge[] = [], movable:number[] = [], seen=new Set<number>();
  for(let i=0;i<count;i++){
    if(!Number.isFinite(mobility[i]) || mobility[i]!<0 || mobility[i]!>1)throw new RangeError("Invalid fabric mobility");
    if(mobility[i]!>0)movable.push(i);
  }
  for(let i=0;i<triangles.length;i+=3) for(let e=0;e<3;e++){
    const a=triangles[i+e]!,b=triangles[i+(e+1)%3]!;
    if(!Number.isInteger(a)||!Number.isInteger(b)||Math.min(a,b)<0||Math.max(a,b)>=count)throw new RangeError("Invalid fabric topology");
    if(a===b || (mobility[a]!+mobility[b]!)===0)continue;
    const id=Math.min(a,b)*count+Math.max(a,b);
    if(seen.has(id))continue;
    seen.add(id);
    const j=a*3,k=b*3;
    edges.push({a,b,rest:Math.hypot(bind[k]!-bind[j]!,bind[k+1]!-bind[j+1]!,bind[k+2]!-bind[j+2]!)});
  }
  const targets = shell ? new Float64Array(count) : undefined;
  if (shell && targets) for (const v of movable) {
    const i=v*3;
    targets[v]=Math.min(clearanceM,shell(bind[i]!,bind[i+1]!,bind[i+2]!));
  }
  const dt=1/120, eps=.00035;
  const drag=Math.exp(-(9+(world.mediumDragPerS??0))*dt);
  if(!Number.isFinite(drag)||drag>1)throw new RangeError("Invalid fabric medium drag");
  for(let tick=0;tick<steps;tick++){
    for(const v of movable)for(let axis=0;axis<3;axis++){
      const i=v*3+axis,value=positions[i]!;
      positions[i]=value+(value-previous[i]!)*drag+world.gravity[axis]!*dt*dt*mobility[v]!;
      previous[i]=value;
    }
    for(let pass=0;pass<4;pass++){
      for(const edge of edges){
        const a=edge.a*3,b=edge.b*3;
        const dx=positions[b]!-positions[a]!,dy=positions[b+1]!-positions[a+1]!,dz=positions[b+2]!-positions[a+2]!;
        const length=Math.hypot(dx,dy,dz), wa=mobility[edge.a]!, wb=mobility[edge.b]!;
        if(length<1e-9)continue;
        const f=(length-edge.rest)*stiffness/(length*(wa+wb));
        positions[a]+=dx*f*wa;positions[a+1]+=dy*f*wa;positions[a+2]+=dz*f*wa;
        positions[b]-=dx*f*wb;positions[b+1]-=dy*f*wb;positions[b+2]-=dz*f*wb;
      }
      for(const v of movable){
        const i=v*3;
        const dx=positions[i]!-bind[i]!,dy=positions[i+1]!-bind[i+1]!,dz=positions[i+2]!-bind[i+2]!;
        const length=Math.hypot(dx,dy,dz), cap=maxTravelM*mobility[v]!;
        if(length>cap){
          const f=cap/length;
          positions[i]=bind[i]!+dx*f;positions[i+1]=bind[i+1]!+dy*f;positions[i+2]=bind[i+2]!+dz*f;
        }
        if(!shell)continue;
        const x=positions[i]!,y=positions[i+1]!,z=positions[i+2]!;
        const penetration=targets![v]!-shell(x,y,z);
        if(!(penetration>0))continue;
        const gx=shell(x+eps,y,z)-shell(x-eps,y,z),gy=shell(x,y+eps,z)-shell(x,y-eps,z),gz=shell(x,y,z+eps)-shell(x,y,z-eps);
        const g=Math.hypot(gx,gy,gz);
        if(g<1e-10)continue;
        positions[i]+=gx*penetration/g;positions[i+1]+=gy*penetration/g;positions[i+2]+=gz*penetration/g;
      }
    }
  }
  return { movable:movable.length, edges:edges.length };
}
