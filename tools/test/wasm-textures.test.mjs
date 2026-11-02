// The WASM texture tools: the integer port's twin, the token page's limits, and what the fdlibm work promises.
import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import path from 'node:path';import test from 'node:test';
import {checkEnvelope,envelopeForm} from '../../packages/keel/src/envelope.ts';
import {intPaint} from '../wasm-textures/int-paint.mjs';
const ROOT=path.resolve(import.meta.dirname,'../..'),here=(f)=>readFileSync(path.join(ROOT,f),'utf8'),page=here('tools/wasm-textures/token.html');
test('the integer painter is repeatable and in range',()=>{const a=intPaint([0,1,2,3,4],2,8,48,7,32768),b=intPaint([0,1,2,3,4],2,8,48,7,32768);assert.deepEqual(a.rgba,b.rgba);assert.equal(a.width,48);assert.equal(a.rgba.length,a.width*a.height*4);for(let i=3;i<a.rgba.length;i+=4)assert.equal(a.rgba[i],255);});
test('a seed moves the integer picture',()=>{assert.notDeepEqual(intPaint([1],2,8,32,1,32768).rgba,intPaint([1],2,8,32,2,32768).rgba);});
test('the integer part uses no float instruction a host could round differently',()=>{const source=here('native/parts/src/textures-int.cpp');assert.doesNotMatch(source,/\b(double|float)\b/);assert.doesNotMatch(source,/#include <(?!stdint)/);});
test('the fdlibm part takes no software fma',()=>{const source=here('native/parts/src/textures-fdlibm.cpp');assert.doesNotMatch(source,/fma\(/);for(const name of ['sin','cos','exp','pow','atan2','atan','tan','asin','acos','log','log2','cbrt','round'])assert.match(source,new RegExp(`double ${name}\\(`));});
test('the token page runs under the shell',()=>{assert.doesNotMatch(page,/content\.(?:json|text)\(/);assert.doesNotMatch(page,/^await /m);assert.doesNotMatch(page,/https?:\/\//);assert.doesNotMatch(page,/new Function|\beval\(/);});
test('the token page carries no module JavaScript',()=>{assert.doesNotMatch(page,/KEEL_ENGINE|materials-glue|keel:\/\/module/);});
test('a textures envelope is wasm only, and its parts are not called kernels',()=>{const digest=(c)=>'0x'+c.repeat(64),e={schema:'keel-envelope@1',id:'keel/materials-textures',version:'0.1.0',contract:{exports:[],vectors:digest('a')},parts:{wasm:[{name:'main',digest:digest('b'),bytes:1},{name:'resample',digest:digest('c'),bytes:1}]},sources:{[digest('b')]:digest('d'),[digest('c')]:digest('e')}};assert.equal(envelopeForm(checkEnvelope(e)),'wasm-only');});
test('publish logs textures apart from sprint 5',()=>{const text=here('tools/wasm-onchain/publish.mjs');assert.match(text,/'wasm-textures'/);assert.match(text,/WORKS\[work\]\[3\]/);});
