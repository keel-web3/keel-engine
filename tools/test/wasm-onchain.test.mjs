// The Sprint 5 works: real parts, sound envelopes, and pages that use only what the registered shell gives them.
import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {createHash} from 'node:crypto';import path from 'node:path';import test from 'node:test';
import {checkEnvelope,envelopeForm,stripEnvelope} from '../../packages/keel/src/envelope.ts';
const ROOT=path.resolve(import.meta.dirname,'../..'),here=(f)=>readFileSync(path.join(ROOT,'tools/wasm-onchain',f),'utf8'),sha=(b)=>'0x'+createHash('sha256').update(b).digest('hex');
const catalog=JSON.parse(readFileSync(path.join(ROOT,'catalog/catalog-v2.json'),'utf8')),envelope=catalog.modules.find((m)=>m.id==='keel/materials').envelope;
test('the shared WASM object is the catalog part',()=>{assert.equal(sha(readFileSync(path.join(ROOT,'catalog/parts/materials.wasm'))),envelope.parts.wasm.find((p)=>p.name==='kernels').digest);});
test('the dual module keeps its three parts',()=>{assert.equal(envelopeForm(checkEnvelope(envelope)),'dual');assert.deepEqual(envelope.parts.js.map((p)=>p.name).sort(),['main','wasm-glue']);});
test('stripping the dual module to js drops the glue',()=>{assert.deepEqual(stripEnvelope(envelope,['js']).parts.js.map((p)=>p.name),['main']);});
test('a page reads the shell only through bytes, url and resources',()=>{for(const page of ['dual.html','wasm-only.html'])assert.doesNotMatch(here(page),/content\.(?:json|text)\(/);});
test('a page has no top-level await and names no network',()=>{for(const page of ['dual.html','wasm-only.html']){const text=here(page);assert.doesNotMatch(text,/^await /m);assert.doesNotMatch(text,/https?:\/\/|fetch\(/);}});
test('the wasm-only work carries no module JavaScript',()=>{assert.doesNotMatch(here('wasm-only.html'),/KEEL_ENGINE|materials-glue/);});
test('publish checks chain, estimate, status and pending receipts',()=>{const text=here('publish.mjs');for(const needle of ['id!==CHAIN_ID','estimateGas','receipt.status!==\'success\'','state.pending','FAILED'])assert.ok(text.includes(needle),needle);});
