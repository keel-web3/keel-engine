import { dhypot } from "@keel-engine/core/dmath";

/** Recover a bind-space normal for a two-bone hinge that straightens in XY.
 * The first bone has weight w, the other rotates by -theta. The target in
 * extended space is (0, radial, z). Leave singular sections unchanged. */
export function blendHingeNormal(n:Float32Array,i:number,cos:number,sin:number,w:number,
  radial:number,z:number,k:number):boolean {
    if (!Number.isInteger(i) || i<0 || i+2>=n.length || !(w>=0 && w<=1 && k>0 && k<=1)) return false;
    const a=w+(1-w)*cos,b=(1-w)*sin;
    // Inverse of the 2x2 in-plane LBS matrix. The hinge axis is unchanged.
    const determinant=a*a+b*b;
    if(!(determinant>1e-8))return false;
    const r=radial/determinant,nx=-b*r,ny=a*r;
    const radius=dhypot(nx,ny,z);
    if(!(radius>1e-6))return false;
    const scale=k/radius;
    const X=n[i]!*(1-k)+nx*scale,Y=n[i+1]!*(1-k)+ny*scale,Z=n[i+2]!*(1-k)+z*scale;
    const length=dhypot(X,Y,Z);
    if(!(length>1e-6))return false;
    const inv=1/length;
    n[i]=X*inv;n[i+1]=Y*inv;n[i+2]=Z*inv;
    return true;
}

type NormalAttribute = {
  getX(i:number):number; getY(i:number):number; getZ(i:number):number;
  setXYZ(i:number,x:number,y:number,z:number):void;
};
type NormalSite = {i:number; weight:number; row:readonly number[]};

/** Two passes over mesh neighbours, rejecting normals across a hard crease.
 * Bind once per patch. Each pass reads the same snapshot regardless of row order.
 * Use a fresh set of posed normals on each frame, then mark the attribute dirty. */
export function bindNormalSmoothing(patch:readonly NormalSite[],minDot=.45){
  const tmp=new Float32Array(3*patch.length);
  return (n:NormalAttribute)=>{
    for(let pass=0;pass<2;pass++){
      for(let j=0;j<patch.length;j++){
        const {i,row,weight}=patch[j]!;
        const x=n.getX(i),y=n.getY(i),z=n.getZ(i);
        let u=0,v=0,w=0,count=0;
        for(const k of row){
          const a=n.getX(k),b=n.getY(k),c=n.getZ(k);
          if(x*a+y*b+z*c<minDot)continue;
          u+=a;v+=b;w+=c;count++;
        }
        if(!count){tmp[3*j]=x;tmp[3*j+1]=y;tmp[3*j+2]=z;continue;}
        const s=weight/count;
        u=u*s+(1-weight)*x;v=v*s+(1-weight)*y;w=w*s+(1-weight)*z;
        const inv=1/(Math.sqrt(u*u+v*v+w*w)||1);
        tmp[3*j]=u*inv;tmp[3*j+1]=v*inv;tmp[3*j+2]=w*inv;
      }
      for(let j=0;j<patch.length;j++)n.setXYZ(patch[j]!.i,tmp[j*3]!,tmp[j*3+1]!,tmp[j*3+2]!);
    }
  };
}
