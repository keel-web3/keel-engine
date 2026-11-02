#!/usr/bin/env node
// Holds the integer part and its JavaScript twin equal, and says how far both sit from the module's own pixels.
//   node tools/wasm-textures/check-int.mjs <textures-int.wasm>
import {readFileSync} from 'node:fs';
import {paintProceduralAtlas} from '../../packages/materials/src/index.ts';
import {intPaint} from './int-paint.mjs';
const NAMES=['bark','foliage','autumn','blossom','snow'],sets=[{f:[0,1,2,4],size:256,seed:7,columns:6,pixels:16,variance:0.5},{f:[0,1,2,3,4],size:1024,seed:1,columns:6,pixels:32,variance:0.5},{f:[1,4],size:2048,seed:3,columns:8,pixels:32,variance:0.9},{f:[3],size:512,seed:12345,columns:4,pixels:64,variance:0.2}];
for(let s=100;s<120;s+=1)sets.push({f:[0,1,2,3,4],size:192,seed:s,columns:6,pixels:16,variance:(s%10)/10});
const m=await WebAssembly.compile(readFileSync(process.argv[2])),imports={};for(const r of WebAssembly.Module.imports(m))(imports[r.module]??={})[r.name]=()=>{};const x=(await WebAssembly.instantiate(m,imports)).exports;x._initialize?.();
export const pack=(f)=>f.reduceRight((n,v)=>n*8+v,0);
const paint=(o)=>{const at=x.kt_paint(pack(o.f),o.f.length,o.columns,o.pixels,o.size,o.seed,Math.round(o.variance*65536));if(!at)throw Error('refused');return new Uint8Array(x.memory.buffer,at,x.kt_width()*x.kt_height()*4).slice();};
let twin=0,total=0,sumAbs=0,exact=0,within8=0,worst=0;const hist=[];
for(const o of sets){const a=paint(o),b=intPaint(o.f,o.columns,o.pixels,o.size,o.seed,Math.round(o.variance*65536)).rgba,js=paintProceduralAtlas({families:o.f.map((i)=>NAMES[i]),size:o.size,seed:o.seed,columns:o.columns,pixels:o.pixels,variance:o.variance}).rgba;
  if(a.length!==b.length||a.length!==js.length)throw Error('sizes differ');let d=0;for(let i=0;i<a.length;i+=1)if(a[i]!==b[i])d+=1;twin+=d;
  for(let i=0;i<a.length;i+=4){let m=0;for(let k=0;k<3;k+=1){const e=Math.abs(a[i+k]-js[i+k]);sumAbs+=e;m=Math.max(m,e);}total+=1;if(m===0)exact+=1;if(m<=8)within8+=1;worst=Math.max(worst,m);}}
console.log(JSON.stringify({sets:sets.length,twinBytesDiffer:twin,pixels:total,sameAsModule:exact/total,within8:within8/total,meanAbsPerChannel:sumAbs/total/3,worst}));
