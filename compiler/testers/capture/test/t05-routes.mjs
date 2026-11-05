// Exercise the reviewed PS2 and Xbox frame adapters with real guest programs.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const [root, runner, entry, ps2rom, ps2tester, xboxrom, xboxtester] = process.argv.slice(2).map(x=>resolve(x))
mkdirSync(root,{recursive:true}); const scratch=join(root,'scratch'); mkdirSync(scratch)
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const base={schema:'molten-capture-request@1',entry,exact:false,scratch,expectedSource:hash(entry)}
function run(name,target,rom,tester,at,patch={},ok=true) {
 const request=join(root,name+'.json'), summary=join(root,name+'.summary.json')
 writeFileSync(request,JSON.stringify({...base,target,rom,tester,at,expectedRom:hash(rom),output:join(root,name),...patch}))
 const env={...process.env,LD_LIBRARY_PATH:process.env[target==='ps2'?'T04_PCSX2_LIBS':'T04_XEMU_LIBS']}
 const p=spawnSync(process.execPath,[runner,request,summary],{env,encoding:'utf8',timeout:180000})
 const result=JSON.parse(readFileSync(summary)); assert.equal(p.status===0,ok,JSON.stringify(result.errors)); assert.equal(result.ok,ok)
 assert.deepEqual(readdirSync(scratch),[],`${name}: owned scratch remains`); return result
}
const ps2=run('ps2','ps2',ps2rom,ps2tester,[0,100,101])
assert.equal(ps2.tickDomain,'pcsx2-gs-presentation'); assert(ps2.frames.every(f=>f.width===640&&f.height===448))
const xbox=run('xbox','xbox',xboxrom,xboxtester,[10000,10001])
assert.equal(xbox.tickDomain,'xemu-frontend-presentation'); assert(xbox.frames.every(f=>f.width===640&&f.height===480))
for (const result of [ps2,xbox]) for (const frame of result.frames) assert.equal(readFileSync(frame.path).subarray(0,8).toString('hex'),'89504e470d0a1a0a')
assert.match(run('ps2','ps2',ps2rom,ps2tester,[0],{},false).errors[0],/output already exists/)
for (const [name,patch,reason] of [['exact',{exact:true},/exact/],['input',{input:'/tmp/input'},/unsupported xemu request field/],['tape',{tape:'/tmp/tape'},/unsupported xemu request field/],['unknown',{unknown:1},/unsupported xemu request field/],['order',{at:[2,1]},/sorted/],['source',{expectedSource:'bad'},/source identity/],['rom',{expectedRom:'bad'},/ROM identity/]]) assert.match(run('bad-'+name,'xbox',xboxrom,xboxtester,[0],patch,false).errors[0],reason)
const fake=join(root,'fake-core'); copyFileSync('/bin/false',fake); writeFileSync(fake+'.json',JSON.stringify({schema:'keel-xemu-capture@1',source:'aa54c34cae1c09410d74c69a44210a9867fe2d16',sha256:hash(fake)}))
assert.match(run('failed-child','xbox',xboxrom,fake,[0],{},false).errors[0],/xemu capture failed/)
const held=join(root,'held-core'), pid=join(root,'held.pid'), request=join(root,'held.json'), summary=join(root,'held.summary.json')
const quotedPid="'"+pid.replaceAll("'","'\\''")+"'"
writeFileSync(held,`#!/bin/sh\ntrap '' TERM\necho $$ > ${quotedPid}\nwhile :; do sleep 1; done\n`,{mode:0o755})
writeFileSync(held+'.json',JSON.stringify({schema:'keel-xemu-capture@1',source:'aa54c34cae1c09410d74c69a44210a9867fe2d16',sha256:hash(held)}))
writeFileSync(request,JSON.stringify({...base,target:'xbox',rom:xboxrom,tester:held,at:[0],output:join(root,'held'),expectedRom:hash(xboxrom)}))
const child=spawn(process.execPath,[runner,request,summary],{env:{...process.env,LD_LIBRARY_PATH:process.env.T04_XEMU_LIBS},stdio:'ignore'})
for(let i=0;i<200&&!existsSync(pid);i++) await new Promise(r=>setTimeout(r,50))
assert(existsSync(pid),'owned emulator did not start');child.kill('SIGTERM')
const status=await Promise.race([new Promise(r=>child.once('close',r)),new Promise((_,reject)=>{const t=setTimeout(()=>reject(Error('interrupted runner did not exit')),15000);t.unref()})])
const interrupted=JSON.parse(readFileSync(summary));assert.notEqual(status,0);assert.match(interrupted.errors[0],/SIGTERM/);assert.equal(interrupted.tickDomain,'xemu-frontend-presentation')
assert.throws(()=>process.kill(Number(readFileSync(pid,'utf8')),0),{code:'ESRCH'});assert.deepEqual(readdirSync(scratch),[])
console.log('PS2 and Xbox real frames, malformed requests, identity, child failure and cleanup pass')
