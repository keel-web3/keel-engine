#!/usr/bin/env node
// Cuts the three texture parts down to what a host calls, and bundles the JS forms for the bench.
//   node tools/wasm-textures/build.mjs            after: cmake --build native/build/parts-o3 --target keel_part_textures-exact keel_part_textures-fdlibm keel_part_textures-int
// Writes out/wasm-textures/parts and prints a byte table. Bytes on chain are the compiler's: see publish.mjs --dry.
import {createHash} from 'node:crypto';import {mkdirSync,readFileSync,writeFileSync} from 'node:fs';import {createRequire} from 'node:module';import path from 'node:path';import {brotliCompressSync,constants} from 'node:zlib';
import {shrink} from '../trial/trim.mjs';
const ROOT=path.resolve(import.meta.dirname,'../..'),OUT=path.join(ROOT,'out/wasm-textures/parts'),BUILT=path.join(ROOT,'native/build/parts-o3/parts');mkdirSync(OUT,{recursive:true});
const require=createRequire(path.join(ROOT,'packages/keel/package.json')),{build}=require('esbuild');
const sha=(b)=>'0x'+createHash('sha256').update(b).digest('hex'),brotli=(b)=>brotliCompressSync(b,{params:{[constants.BROTLI_PARAM_QUALITY]:11,[constants.BROTLI_PARAM_LGWIN]:24}}).length;
const KP=['kp_paint','kp_atlas_rgba','kp_atlas_width','kp_atlas_height'],KT=['kt_paint','kt_width','kt_height'];
const row={};const add=(name,bytes)=>{row[name]={raw:bytes.length,brotli:brotli(bytes),carriedEstimate:Math.ceil(brotli(bytes)*19226/15220),sha256:sha(bytes)};};
for(const [name,keep] of [['textures-exact',KP],['textures-fdlibm',KP],['textures-int',KT]]){const file=path.join(OUT,`${name}.wasm`);shrink(path.join(BUILT,`keel_part_${name}.wasm`),file,keep,'-O3');add(`${name}.wasm`,readFileSync(file));}
shrink(path.join(BUILT,'keel_part_textures-int.wasm'),path.join(OUT,'textures-int-bench.wasm'),[...KT,'kt_sin'],'-O3');
const size=path.join(OUT,'textures-int-oz.wasm');shrink(path.join(BUILT,'keel_part_textures-int.wasm'),size,KT,'-Oz');add('textures-int-oz.wasm',readFileSync(size));
add('materials.wasm (catalog)',readFileSync(path.join(ROOT,'catalog/parts/materials.wasm')));
// The same job in JavaScript: only what paintProceduralAtlas reaches, minified, so JS isn't charged for the rest of the module.
const bundle=async(contents,outfile,resolveDir=ROOT)=>{await build({stdin:{contents,resolveDir,loader:'js'},bundle:true,format:'esm',platform:'browser',target:'es2022',minify:true,outfile,logLevel:'error'});return readFileSync(outfile);};
add('atlas JS, minified',await bundle(`export {paintProceduralAtlas} from ${JSON.stringify(path.join(ROOT,'packages/materials/src/atlas.ts'))};`,path.join(OUT,'atlas.min.js')));
add('integer JS, minified',await bundle(`export {intPaint,isin} from ${JSON.stringify(path.join(ROOT,'tools/wasm-textures/int-paint.mjs'))};`,path.join(OUT,'int-paint.min.js')));
writeFileSync(path.join(OUT,'bytes.json'),JSON.stringify(row,null,1)+'\n');
console.table(Object.fromEntries(Object.entries(row).map(([k,v])=>[k,{raw:v.raw,brotli:v.brotli,carriedEstimate:v.carriedEstimate}])));
