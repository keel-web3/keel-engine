#!/usr/bin/env node
// Builds the two textures works: `textures` paints with fdlibm and matches the dual token's pixels, `textures-int` paints in integers and doesn't.
// Neither carries module JavaScript. Both reuse the shared materials.wasm object for resample and quantize.
//   node tools/wasm-textures/build.mjs && node tools/wasm-textures/build-token.mjs
// Writes out/wasm-onchain/<work>/, which tools/wasm-onchain/publish.mjs, readback.mjs and play.mjs read.
import {createHash} from 'node:crypto';import {mkdirSync,readFileSync,writeFileSync} from 'node:fs';import path from 'node:path';import {deflateSync} from 'node:zlib';
import {paintProceduralAtlas,resampleArea,quantize} from '../../packages/materials/src/index.ts';
import {intPaint} from './int-paint.mjs';
const ROOT=path.resolve(import.meta.dirname,'../..'),OUT=path.join(ROOT,'out/wasm-onchain'),PARTS=path.join(ROOT,'out/wasm-textures/parts');
const sha=(b)=>'0x'+createHash('sha256').update(b).digest('hex'),catalog=JSON.parse(readFileSync(path.join(ROOT,'catalog/catalog-v2.json'),'utf8')),materials=catalog.modules.find((m)=>m.id==='keel/materials');
const kernels=materials.envelope.parts.wasm.find((p)=>p.name==='kernels'),shared=readFileSync(path.join(ROOT,'catalog/parts/materials.wasm'));if(sha(shared)!==kernels.digest)throw Error('materials.wasm is not the catalog\'s bytes');
const NAMES=['bark','foliage','autumn','snow'],FAMILIES=[0,1,2,4],colours=24,base={columns:6,pixels:16,size:256,seed:7,variance:0.5},painted={fdlibm:paintProceduralAtlas({families:NAMES,...base}),int:intPaint(FAMILIES,base.columns,base.pixels,base.size,base.seed,32768)};
const crop=(atlas,side)=>{const rgba=new Uint8Array(side*side*4);for(let row=0;row<side;row+=1)rgba.set(atlas.rgba.subarray(row*atlas.width*4,(row*atlas.width+side)*4),row*side*4);return {width:side,height:side,rgba};};
// A poster: the work's own picture, as a plain PNG with no filter.
const crcTable=Int32Array.from({length:256},(_,n)=>{let c=n;for(let k=0;k<8;k+=1)c=c&1?0xedb88320^(c>>>1):c>>>1;return c;}),crc=(b)=>{let c=-1;for(const v of b)c=crcTable[(c^v)&255]^(c>>>8);return (c^-1)>>>0;};
const chunk=(type,data)=>{const body=Buffer.concat([Buffer.from(type),data]),len=Buffer.alloc(4),sum=Buffer.alloc(4);len.writeUInt32BE(data.length);sum.writeUInt32BE(crc(body));return Buffer.concat([len,body,sum]);};
const poster=(atlas)=>{const p=resampleArea(crop(atlas,96),32,32),raw=Buffer.alloc(32*(32*3+1));let at=0;for(let y=0;y<32;y+=1){raw[at++]=0;for(let x=0;x<32;x+=1){const i=(y*32+x)*4;raw[at++]=p.rgba[i];raw[at++]=p.rgba[i+1];raw[at++]=p.rgba[i+2];}}const head=Buffer.alloc(13);head.writeUInt32BE(32,0);head.writeUInt32BE(32,4);head[8]=8;head[9]=2;return Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',head),chunk('IDAT',deflateSync(raw,{level:9})),chunk('IEND',Buffer.alloc(0))]);};
const source=(...files)=>sha(Buffer.concat(files.map((f)=>readFileSync(path.join(ROOT,f)))));
const works={
  textures:{generator:'fdlibm',file:'textures-fdlibm.wasm',exports:['kp_alloc','kp_free','kp_paint','kp_atlas_rgba','kp_atlas_width','kp_atlas_height'],source:source('native/parts/src/textures-fdlibm.cpp','native/parts/src/textures.hpp','native/keel/src/materials/atlas.cpp'),atlas:{families:NAMES.join(','),...base}},
  'textures-int':{generator:'integer',file:'textures-int.wasm',exports:['kt_paint','kt_width','kt_height'],source:source('native/parts/src/textures-int.cpp'),atlas:{packed:FAMILIES.reduceRight((n,v)=>n*8+v,0),count:FAMILIES.length,...base,varianceQ16:32768}},
};
const report={};
for(const [work,w] of Object.entries(works)){
  const atlas=painted[w.generator==='fdlibm'?'fdlibm':'int'],part=readFileSync(path.join(PARTS,w.file)),small=resampleArea(crop(atlas,96),48,48),cut=quantize(small.rgba,colours);
  const envelope={schema:'keel-envelope@1',id:'keel/materials-textures',version:materials.version,contract:{exports:[...w.exports,'kp_resample','kp_resized','kp_quantize','kp_cut_palette','kp_cut_palette_len','kp_cut_indices','kp_cut_indices_len'],vectors:materials.envelope.contract.vectors},parts:{wasm:[{name:'main',digest:sha(part),bytes:part.length},{name:'resample',digest:kernels.digest,bytes:kernels.bytes}]},sources:{[sha(part)]:w.source,[kernels.digest]:materials.envelope.sources[kernels.digest]}};
  const expected={generator:w.generator,atlas:w.atlas,colours,rgba:sha(atlas.rgba),resample:sha(small.rgba),indices:sha(cut.indices)};
  const json=(v)=>Buffer.from(JSON.stringify(v)),asset=(id,bytes,mediaType)=>({id,role:'asset',mediaType,aliases:[id],bytes});
  const files=[{id:'index.html',role:'entrypoint',mediaType:'text/html',aliases:['index.html'],bytes:readFileSync(path.join(import.meta.dirname,'token.html'))},asset('textures.wasm',part,'application/wasm'),asset('materials.wasm',shared,'application/wasm'),asset('envelope.json',json(envelope),'application/json'),asset('expected.json',json(expected),'application/json')];
  const dir=path.join(OUT,work);mkdirSync(dir,{recursive:true});
  for(const f of files)writeFileSync(path.join(dir,f.id),f.bytes);
  writeFileSync(path.join(dir,'resources.json'),JSON.stringify(files.map((f)=>({id:f.id,role:f.role,mediaType:f.mediaType,aliases:f.aliases,file:f.id})),null,1));writeFileSync(path.join(dir,'poster.png'),poster(atlas));
  report[work]={wasm:part.length,digest:sha(part),expected:{rgba:expected.rgba,resample:expected.resample,indices:expected.indices}};
}
console.log(JSON.stringify(report,null,1));
