#!/usr/bin/env node
// The byte report: what each work stored, shared and returned, from the transaction log and the bytes the chain returned.  node tools/wasm-onchain/report.mjs
import {readFileSync,writeFileSync} from 'node:fs';import {brotliCompressSync,constants} from 'node:zlib';import path from 'node:path';
const ROOT=path.resolve(import.meta.dirname,'../..'),OUT=path.join(ROOT,'out/wasm-onchain'),lines=readFileSync(path.join(ROOT,'docs/evidence/sprint-5/transactions.jsonl'),'utf8').trim().split('\n').map((l)=>JSON.parse(l)),report={};
const brotli=(b)=>brotliCompressSync(b,{params:{[constants.BROTLI_PARAM_QUALITY]:11,[constants.BROTLI_PARAM_LGWIN]:24}}).length;
for(const work of ['dual','wasm-only']){const dir=path.join(OUT,work),html=readFileSync(path.join(dir,'sepolia/token.html'),'utf8'),uri=readFileSync(path.join(dir,'sepolia/tokenURI.raw')),txs=lines.filter((l)=>l.work===work),plan=JSON.parse(readFileSync(path.join(dir,'sepolia/calls.json'),'utf8'));
  const resources=JSON.parse(readFileSync(path.join(dir,'resources.json'),'utf8')).map((r)=>{const b=readFileSync(path.join(dir,r.file));return {id:r.id,mediaType:r.mediaType,bytes:b.length,brotli:brotli(b)};});
  const packs=[...html.matchAll(/"objectId":"(0x[0-9a-f]{64})","storedIntegrity":\{"algorithm":"sha256","digest":"0x[0-9a-f]{64}","byteLength":(\d+)\},"storedDense":"([^"]*)"/g)].map((m)=>({objectId:m[1],compressed:+m[2],carried:m[3].length}));
  const phases={};for(const t of txs)(phases[t.purpose]??={count:0,gas:0}).count+=1,phases[t.purpose].gas+=+t.gasUsed;
  report[work]={collection:plan.collection,source:resources,sourceBytes:resources.reduce((n,r)=>n+r.bytes,0),...plan.summary,journalKeys:undefined,packs,tokenUriBytes:uri.length,htmlBytes:html.length,transactions:txs.length,gasUsed:txs.reduce((n,t)=>n+ +t.gasUsed,0),feeEth:Number(txs.reduce((n,t)=>n+BigInt(t.feeWei),0n))/1e18,phases,failed:txs.filter((t)=>t.status!=='success').length};}
const a=new Set(report.dual.packs.map((p)=>p.objectId)),shared=report['wasm-only'].packs.filter((p)=>a.has(p.objectId));
report.shared={objects:shared,note:'objects both tokens return, stored once'};
writeFileSync(path.join(ROOT,'docs/evidence/sprint-5/byte-report.json'),JSON.stringify(report,null,1)+'\n');console.log(JSON.stringify({dual:{...report.dual,source:undefined},wasmOnly:{...report['wasm-only'],source:undefined},shared},null,0));
