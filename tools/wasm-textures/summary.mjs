#!/usr/bin/env node
// Prints the bench results: node tools/wasm-textures/summary.mjs <result.json> ...
import {readFileSync} from 'node:fs';
const hashes={};for(const f of process.argv.slice(2)){const r=JSON.parse(readFileSync(f,'utf8')),name=f.split('/').pop().replace('.json','');if(r.failed)console.log(name,'FAILED',r.failed);console.log(name,(r.browser??'').slice(-44));
  console.table(Object.fromEntries((r.out??[]).map((o)=>[o.label,Object.fromEntries(Object.entries(o.ms).map(([k,v])=>[k,+v.toFixed(v<1?4:1)]))])));console.log(JSON.stringify(r.cross),JSON.stringify((r.cold??[]).map((c)=>[c.form,+c.startMs.toFixed(1),+c.firstMs.toFixed(1)])));
  console.log('seed sets differing from this browser\'s JS:',(r.seeds??[]).filter((s)=>s['exact-wasm']||s['fdlibm-wasm']).length,'of',(r.seeds??[]).length);hashes[name]=r.hashes;}
const labels=Object.keys(Object.values(hashes)[0]??{});for(const l of labels){const row={};for(const [n,h] of Object.entries(hashes))if(h?.[l])row[n]=h[l];console.log(l);console.table(row);}
