import type { Vec3Like } from "@keel-engine/core";

/** Orthogonal unit receiver axes; u × v points towards the particles. Light points towards the emitter. */
export interface ParticleReceiver {
  origin: Vec3Like; u: Vec3Like; v: Vec3Like; width: number; height: number;
  light: Vec3Like; angularRadius: number;
}
const dot=(a:Vec3Like,b:Vec3Like)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];

/** A bounded R8 optical-opacity field for a planar receiver. Splat only living source particles. */
export function createParticleShadowField(cols:number,rows:number) {
  if(!Number.isInteger(cols)||!Number.isInteger(rows)||cols<2||rows<2)throw new RangeError("particle shadow dimensions");
  const data=new Uint8Array(cols*rows);
  let receiver:ParticleReceiver,lightU=0,lightV=0,incidence=0,active=false;
  const n:[number,number,number]=[0,0,0];
  function begin(r:ParticleReceiver){
    receiver=r;active=false;data.fill(0);
    n[0]=r.u[1]*r.v[2]-r.u[2]*r.v[1];n[1]=r.u[2]*r.v[0]-r.u[0]*r.v[2];n[2]=r.u[0]*r.v[1]-r.u[1]*r.v[0];
    incidence=dot(n,r.light);lightU=dot(r.u,r.light);lightV=dot(r.v,r.light);
  }
  function splat(p:Vec3Like,axis:Vec3Like,radius:number,opacity:number){
    if(!(incidence>.02&&radius>0&&opacity>.001))return;
    const r=receiver,x=p[0]-r.origin[0],y=p[1]-r.origin[1],z=p[2]-r.origin[2];
    const t=(x*n[0]+y*n[1]+z*n[2])/incidence;
    if(t<0)return;
    const sx=cols/r.width,sy=rows/r.height;
    const cx=(x*r.u[0]+y*r.u[1]+z*r.u[2]-t*lightU)*sx+cols*.5-.5;
    const cy=(x*r.v[0]+y*r.v[1]+z*r.v[2]-t*lightV)*sy+rows*.5-.5;
    const variance=(radius*.44)**2,penumbra=(t*r.angularRadius*.5)**2;
    const slopeU=lightU/incidence,slopeV=lightV/incidence;
    const axisN=dot(axis,n),a=(dot(axis,r.u)-axisN*slopeU)*.32,b=(dot(axis,r.v)-axisN*slopeV)*.32;
    const xx=variance*(1+slopeU*slopeU)+a*a,yy=variance*(1+slopeV*slopeV)+b*b,xy=variance*slopeU*slopeV+a*b;
    const X=xx*sx*sx+penumbra*sx*sx+.22,Y=yy*sy*sy+penumbra*sy*sy+.22,Z=xy*sx*sy;
    const det=X*Y-Z*Z;
    const tau=-Math.log1p(-Math.min(.98,opacity))*Math.sqrt(Math.max(0,xx*yy-xy*xy)/det)*sx*sy;
    const rx=3*Math.sqrt(X),ry=3*Math.sqrt(Y);
    const x0=Math.max(0,Math.ceil(cx-rx)),x1=Math.min(cols-1,Math.floor(cx+rx));
    const y0=Math.max(0,Math.ceil(cy-ry)),y1=Math.min(rows-1,Math.floor(cy+ry));
    for(let j=y0;j<=y1;j++)for(let i=x0;i<=x1;i++){
      const dx=i-cx,dy=j-cy,q=(Y*dx*dx-2*Z*dx*dy+X*dy*dy)/det;
      if(q>9)continue;
      const k=j*cols+i,prior=data[k]!;
      const next=255-Math.round((255-prior)*Math.exp(-tau*Math.exp(-.5*q)));
      if(next>prior){data[k]=next;active=true;}
    }
  }
  return {data,begin,splat,get active(){return active;}};
}
