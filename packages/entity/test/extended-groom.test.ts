import assert from "node:assert/strict";
import test from "node:test";
import {EXTENDED_STYLE_CATALOGUE,extendedGroom,hairOf,stylePins,validateHair,type V3} from "../src/character-hair/index.ts";

const ell={c:[0,.055,0] as V3,r:[.074,.092,.092] as V3};
const scalp=(p:V3)=>{
  const v=[p[0]-ell.c[0],p[1]-ell.c[1],p[2]-ell.c[2]];
  const r=Math.hypot(...v.map((n,i)=>n/ell.r[i]!))||1;
  const q=v.map((n,i)=>ell.c[i]!+n/r) as [number,number,number];
  const n=v.map((a,i)=>a/(ell.r[i]!**2));
  const l=Math.hypot(...n)||1;
  return {p:q,n:n.map(a=>a/l) as [number,number,number]};
};

test("the extended hairstyles have finite native guides with split tails on both frames",()=>{
  for(const frame of ["f","m"] as const){
    for(const entry of EXTENDED_STYLE_CATALOGUE){
      const recipe=hairOf("groom-review",{frame},stylePins(entry.id));
      assert.deepEqual(validateHair(recipe),[]);
      const groom=extendedGroom(recipe.style,ell,scalp);
      assert.ok(groom);
      for(const p of [[-.035,.126,.041],[.035,.126,.041],[0,.14,-.029]] as const){
        const root=scalp(p);
        for(let i=0;i<groom.samples;i++){
          assert.ok(groom.guide(root.p,root.n,i/(groom.samples-1)).every(Number.isFinite));
        }
      }
      if(recipe.style.tie==="pigtails"||recipe.style.tie==="braided-pigtails"){
        assert.equal(groom.gathers?.length,2);
        assert.ok(groom.gathers![0]![0]<0&&groom.gathers![1]![0]>0);
      }
    }
  }
});
