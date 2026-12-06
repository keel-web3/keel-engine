import {test} from "node:test";
import assert from "node:assert/strict";
import {createParticleShadowField,type ParticleReceiver} from "../src/soft-shadow.ts";
const plane:ParticleReceiver={origin:[0,0,0],u:[0,0,-1],v:[0,1,0],width:2,height:2,light:[.8,.6,0],angularRadius:.16};
test("smoke projects down-light, broadens with distance and composes extinction",()=>{
 const f=createParticleShadowField(96,96);
 function sample(x:number,n:number){f.begin(plane);for(let i=0;i<n;i++)f.splat([x,x*.75,0],[0,.02,0],.06,.46);
  let sum=0,peak=0,m=0,cy=0;for(let j=0;j<96;j++)for(let i=0;i<96;i++){const v=f.data[j*96+i]!;sum+=v;peak=Math.max(v,peak);m+=(j-47.5)**2*v;cy+=j*v;}
  return {sum,peak,variance:m/sum,cy:cy/sum};}
 const near=sample(.04,1),far=sample(.6,1),double=sample(.04,2);
 assert.ok(near.peak>far.peak&&far.variance>near.variance);assert.ok(Math.abs(near.cy-47.5)<.1);
 assert.ok(double.peak>near.peak&&double.peak<near.peak*2);assert.ok(Math.abs(far.sum-near.sum)<near.sum*.3);
 f.begin(plane);f.splat([-.1,0,0],[0,0,0],.1,.5);assert.equal(f.active,false);
 f.splat([0,0,9],[0,0,0],.1,.5);assert.equal(f.active,false);
 f.begin({...plane,light:[0,1,0]});f.splat([.2,0,0],[0,0,0],.1,.5);assert.ok(f.data.every(x=>x===0));
});
