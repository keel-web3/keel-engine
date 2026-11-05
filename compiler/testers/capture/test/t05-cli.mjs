// Real Molten CLI capture and APNG proof for a configured PS2 or Xbox tester.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const [molten,entry,target,verifier,root]=process.argv.slice(2)
assert(['ps2','xbox'].includes(target));const out=resolve(root),scope=join(out,'scope');mkdirSync(scope,{recursive:true})
function call(name,command,args,ok=true) {
 const p=spawnSync(molten,[command,entry,'--target',target,'-o',join(out,name),'--json',...args],{env:{...process.env,TMPDIR:scope},encoding:'utf8',timeout:180000})
 assert.notEqual(p.status,null,p.stderr);const result=JSON.parse(p.stdout);writeFileSync(join(out,name+'.json'),p.stdout)
 assert.equal(p.status===0,ok,p.stdout+p.stderr);assert.equal(result.ok,ok);assert(!readdirSync(scope).some(x=>x.startsWith('molten-capture-')));return result
}
const ticks=target==='ps2'?[60,61,62]:[10000,10001,10002]
const shot=call('shot','shot',['--at',`${ticks[0]},${ticks[1]}`]);const record=call('record','record',['--from',String(ticks[0]),'--to',String(ticks[2]),'--fps','10'])
const domain=target==='ps2'?'pcsx2-gs-presentation':'xemu-frontend-presentation',height=target==='ps2'?448:480
for(const result of [shot,record]) {assert.equal(result.tickDomain,domain);assert.equal(result.width,640);assert.equal(result.height,height);assert.equal(result.exact,false)}
const verify=spawnSync('python3',[verifier,join(out,'record.json'),ticks.join(','),'10',target],{encoding:'utf8',timeout:120000});assert.equal(verify.status,0,verify.stderr);writeFileSync(join(out,'verify.log'),verify.stdout)
for(const [name,args,reason] of [['exact',['--exact'],/exact capture/],['seed',['--seed','1'],/seed override/],['camera',['--camera','1'],/camera and object/],['size',['--size','1x1'],/requested (size|raster)/]]) assert.match(call('bad-'+name,'shot',args,false).errors[0],reason)
console.log(`${target} real Molten CLI shot, APNG decode, refusal and scratch cleanup pass`)
