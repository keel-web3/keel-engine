#!/usr/bin/env node
// The byte report for the textures works, from what the fork returned: node tools/wasm-textures/report.mjs
import {readFileSync,writeFileSync} from 'node:fs';import path from 'node:path';import {brotliCompressSync,constants} from 'node:zlib';
const ROOT=path.resolve(import.meta.dirname,'../..'),OUT=path.join(ROOT,'out/wasm-onchain'),report={};
const brotli=(b)=>brotliCompressSync(b,{params:{[constants.BROTLI_PARAM_QUALITY]:11,[constants.BROTLI_PARAM_LGWIN]:24}}).length;
for(const work of ['textures','textures-int']){const dir=path.join(OUT,work),html=readFileSync(path.join(dir,'fork/token.html'),'utf8'),uri=readFileSync(path.join(dir,'fork/tokenURI.raw')),plan=JSON.parse(readFileSync(path.join(dir,'fork/calls.json'),'utf8')),txs=readFileSync(path.join(dir,'fork/transactions.jsonl'),'utf8').trim().split('\n').map((l)=>JSON.parse(l));
  const source=JSON.parse(readFileSync(path.join(dir,'resources.json'),'utf8')).map((r)=>{const b=readFileSync(path.join(dir,r.file));return {id:r.id,bytes:b.length,brotli:brotli(b)};});
  const packs=[...html.matchAll(/"objectId":"(0x[0-9a-f]{64})","storedIntegrity":\{"algorithm":"sha256","digest":"0x[0-9a-f]{64}","byteLength":(\d+)\},"storedDense":"([^"]*)"/g)].map((m)=>({objectId:m[1],compressed:+m[2],carried:m[3].length}));
  report[work]={source,sourceBytes:source.reduce((n,r)=>n+r.bytes,0),...plan.summary,journalKeys:undefined,packs,tokenUriBytes:uri.length,htmlBytes:html.length,calls:txs.length,reverted:txs.filter((t)=>t.status!=='success').length,forkGas:txs.reduce((n,t)=>n+ +t.gasUsed,0),largestForkGas:Math.max(...txs.map((t)=>+t.gasUsed))};}
writeFileSync(path.join(ROOT,'docs/evidence/wasm-textures/byte-report.json'),JSON.stringify(report,null,1)+'\n');console.log(JSON.stringify(report,null,0));
