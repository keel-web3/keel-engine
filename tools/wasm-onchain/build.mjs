// Builds the two works that prove WASM through KEEL Inline: one dual module and one WASM-only module, both from catalog/parts, sharing one object.
//   KEEL_BUILT_ROOT=<checkout with built dist/> node tools/wasm-onchain/build.mjs
// Every part is checked against the catalog before it's used. Writes out/wasm-onchain/<work>/ and resources.json.
import {createHash} from 'node:crypto';import {mkdirSync,readFileSync,writeFileSync} from 'node:fs';import path from 'node:path';import {deflateSync} from 'node:zlib';
import {paintProceduralAtlas,resampleArea,quantize} from '../../packages/materials/src/index.ts';
const ROOT=path.resolve(import.meta.dirname,'../..'),BUILT=process.env.KEEL_BUILT_ROOT??ROOT,OUT=path.join(ROOT,'out/wasm-onchain');
const sha=(b)=>'0x'+createHash('sha256').update(b).digest('hex'),catalog=JSON.parse(readFileSync(path.join(ROOT,'catalog/catalog-v2.json'),'utf8'));
const entry=(id)=>catalog.modules.find((m)=>m.id===id),checked=(file,digest,root=ROOT)=>{const bytes=readFileSync(path.join(root,file));if(sha(bytes)!==digest)throw Error(`${file} is not the catalog's bytes`);return bytes;};
const materials=entry('keel/materials'),runtime=entry('keel/runtime'),envelope=materials.envelope,part=(form,name)=>envelope.parts[form].find((p)=>p.name===name);
const wasm=checked('catalog/parts/materials.wasm',part('wasm','kernels').digest),glue=checked('catalog/parts/materials.glue.js',part('js','wasm-glue').digest);
const js=checked('packages/materials/dist/keel-engine-materials.min.js',part('js','main').digest,BUILT),run=checked('packages/runtime/dist/keel-engine-runtime.min.js',runtime.output.digest,BUILT);
// Contract vectors the pages check: what the module's own TypeScript gives, in Node, on the input each page starts from.
const atlasOptions={size:256,seed:7,columns:6,pixels:16,families:['bark','foliage','autumn','snow']},colours=24,atlas=paintProceduralAtlas(atlasOptions);
const crop=()=>{const size=96,rgba=new Uint8Array(size*size*4);for(let row=0;row<size;row+=1)rgba.set(atlas.rgba.subarray(row*atlas.width*4,(row*atlas.width+size)*4),row*size*4);return {width:size,height:size,rgba};};
const small=resampleArea(crop(),48,48),cut=quantize(small.rgba,colours);
const paint=(size,t)=>{const rgba=new Uint8Array(size*size*4);for(let y=0;y<size;y+=1)for(let x=0;x<size;x+=1){const i=(y*size+x)*4,v=(x*x+y*y+t*97)>>>4,w=((x^y)+t)&255;rgba[i]=v&255;rgba[i+1]=w;rgba[i+2]=(v+w)>>>1&255;rgba[i+3]=255;}return rgba;};
const size=192,small2=resampleArea({width:size,height:size,rgba:paint(size,0)},128,128),cut2=quantize(small2.rgba,colours);
// A poster: the module's own picture, as a plain PNG with no filter.
const crcTable=Int32Array.from({length:256},(_,n)=>{let c=n;for(let k=0;k<8;k+=1)c=c&1?0xedb88320^(c>>>1):c>>>1;return c;}),crc=(b)=>{let c=-1;for(const v of b)c=crcTable[(c^v)&255]^(c>>>8);return (c^-1)>>>0;};
const chunk=(type,data)=>{const body=Buffer.concat([Buffer.from(type),data]),len=Buffer.alloc(4),sum=Buffer.alloc(4);len.writeUInt32BE(data.length);sum.writeUInt32BE(crc(body));return Buffer.concat([len,body,sum]);};
const posterPixels=resampleArea(crop(),32,32),raw=Buffer.alloc(33*32*3);{let at=0;for(let y=0;y<32;y+=1){raw[at++]=0;for(let x=0;x<32;x+=1){const i=(y*32+x)*4;raw[at++]=posterPixels.rgba[i];raw[at++]=posterPixels.rgba[i+1];raw[at++]=posterPixels.rgba[i+2];}}}
const header=Buffer.alloc(13);header.writeUInt32BE(32,0);header.writeUInt32BE(32,4);header[8]=8;header[9]=2;
const poster=Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',header),chunk('IDAT',deflateSync(raw.subarray(0,32*(32*3+1)),{level:9})),chunk('IEND',Buffer.alloc(0))]);
const wasmOnly={schema:'keel-envelope@1',id:'keel/materials-kernels',version:materials.version,contract:{exports:['kp_alloc','kp_cut_indices','kp_cut_indices_len','kp_cut_palette','kp_cut_palette_len','kp_free','kp_quantize','kp_resample','kp_resized'],vectors:envelope.contract.vectors},parts:{wasm:[{name:'main',digest:part('wasm','kernels').digest,bytes:wasm.length}]},sources:{[part('wasm','kernels').digest]:envelope.sources[part('wasm','kernels').digest]}};
const write=(work,files)=>{const dir=path.join(OUT,work);mkdirSync(dir,{recursive:true});const resources=[];for(const f of files){writeFileSync(path.join(dir,f.id.replaceAll('/','_')),f.bytes);resources.push({id:f.id,role:f.role,mediaType:f.mediaType,aliases:f.aliases,file:f.id.replaceAll('/','_')});}writeFileSync(path.join(dir,'resources.json'),JSON.stringify(resources,null,1));writeFileSync(path.join(dir,'poster.png'),poster);};
const json=(v)=>Buffer.from(JSON.stringify(v)),here=(f)=>readFileSync(path.join(import.meta.dirname,f)),hex=(b)=>sha(b);
const asset=(id,bytes,mediaType)=>({id,role:'asset',mediaType,aliases:[id],bytes}),shared=asset('materials.wasm',wasm,'application/wasm');
write('dual',[{id:'index.html',role:'entrypoint',mediaType:'text/html',aliases:['index.html'],bytes:here('dual.html')},{id:'materials-glue.js',role:'module',mediaType:'text/javascript',aliases:['keel://module/materials-glue.js'],bytes:glue},asset('keel-runtime.js',run,'text/javascript'),asset('keel-materials.js',js,'text/javascript'),shared,asset('envelope.json',json(envelope),'application/json'),asset('expected.json',json({atlas:atlasOptions,colours,resample:hex(small.rgba),indices:hex(cut.indices)}),'application/json')]);
write('wasm-only',[{id:'index.html',role:'entrypoint',mediaType:'text/html',aliases:['index.html'],bytes:here('wasm-only.html')},shared,asset('envelope.json',json(wasmOnly),'application/json'),asset('expected.json',json({size,colours,resample:hex(small2.rgba),indices:hex(cut2.indices)}),'application/json')]);
console.log(JSON.stringify({wasm:{bytes:wasm.length,digest:sha(wasm)},dualJs:js.length,glue:glue.length,runtime:run.length,poster:poster.length,paletteBytes:cut.palette.length,paletteColours:cut.palette.length/ colours}));
