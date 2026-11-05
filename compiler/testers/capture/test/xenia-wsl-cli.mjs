// Real WSL Molten CLI capture through the opted-in Windows Xenia bridge.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { appendFileSync, copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { isAbsolute, join, resolve } from 'node:path'
const [molten,entry,verifier,root,xex]=process.argv.slice(2).map(x=>resolve(x))
const scope=join(root,'scope'),testers=join(root,'testers');mkdirSync(scope,{recursive:true});mkdirSync(testers,{recursive:true})
assert.deepEqual(readdirSync(testers),[])
const env={...process.env,TMPDIR:scope,KEEL_CAPTURE_TESTERS_DIR:testers}
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const mapped=spawnSync('wslpath',['-u',process.env.KEEL_CAPTURE_XENIA_WINDOWS_CORE],{encoding:'utf8'});assert.equal(mapped.status,0,mapped.stderr)
const core=mapped.stdout.trim(),coreBefore=hash(core),receiptBefore=readFileSync(core+'.json')
function call(name,command,args,ok=true,extra={}) {
 const p=spawnSync('timeout',['--signal=TERM','--kill-after=20s','300s',molten,command,entry,'--target','xbox360','-o',join(root,name),'--json',...args],{env:{...env,...extra},encoding:'utf8',timeout:330000})
 assert.notEqual(p.status,null,p.stderr);const result=JSON.parse(p.stdout);writeFileSync(join(root,name+'.json'),p.stdout);writeFileSync(join(root,name+'.stderr'),p.stderr)
 assert.equal(p.status===0,ok,p.stdout+p.stderr);assert.equal(result.ok,ok);assert(!readdirSync(scope).some(x=>x.startsWith('molten-capture-')),`${name}: capture scratch remains`);return result
}
function check(result,ticks) {
 assert.equal(result.route,'xenia');assert.equal(result.tickDomain,'xenia-d3d12-guest-presentation');assert.equal(result.renderer,'xenia-d3d12-guest-texture');assert.equal(result.exact,false)
 assert.equal(result.width,1280);assert.equal(result.height,720);assert.equal(result.entry,entry);assert.match(result.rom,/^sha256:[0-9a-f]{64}$/);assert.match(result.tester,/^sha256:[0-9a-f]{64}$/)
 assert.deepEqual(result.frames.map(f=>f.tick),ticks);for(const f of result.frames){assert(isAbsolute(f.path));assert(f.path.startsWith(root+'/'));assert.equal(readFileSync(f.path).subarray(0,8).toString('hex'),'89504e470d0a1a0a')}
}
const shot=call('shot','shot',['--at','10,11']);check(shot,[10,11]);assert.deepEqual(readdirSync(testers),[],'automatic setup must stay in capture scratch')
const setup=spawnSync('node',[join(process.env.KEEL_ENGINE,'compiler/testers/capture/setup.mjs'),'xenia',join(testers,'xenia_capture')],{env,encoding:'utf8',timeout:30000})
assert.equal(setup.status,0,setup.stdout+setup.stderr);const info=JSON.parse(setup.stdout);assert.equal(info.route,'xenia-wsl-alias');assert.equal(info.testerSha256,shot.tester)
const record=call('record','record',['--from','10','--to','12','--fps','10']);check(record,[10,11,12])
assert(isAbsolute(record.clip) && record.clip.startsWith(root+'/'),'recording path must be an absolute Linux path')
const verify=spawnSync('python3',[verifier,join(root,'record.json'),'10,11,12','10','xbox360'],{encoding:'utf8',timeout:120000});assert.equal(verify.status,0,verify.stderr);writeFileSync(join(root,'verify.log'),verify.stdout)
for(const [name,args,reason] of [['exact',['--exact'],/exact capture/],['seed',['--seed','1'],/seed override/],['camera',['--camera','1'],/camera and object/],['size',['--size','1x1'],/requested (size|raster)/]]) assert.match(call('bad-'+name,'shot',args,false).errors[0],reason)
const replay=JSON.parse(readFileSync(join(process.env.KEEL_ENGINE,'compiler/examples/early3d_play.replay.json'),'utf8'));replay.target='xbox360'
const input=join(root,'input.json'),tape=join(root,'tape.json');writeFileSync(input,JSON.stringify(replay));writeFileSync(tape,'{}')
for(const [name,path] of [['input',input],['tape',tape]]) assert.match(call('bad-'+name,'shot',['--'+name,path],false).errors[0],/unsupported xenia request field|not supported/)
const runner=join(process.env.KEEL_ENGINE,'compiler/testers/capture/run.mjs')
for(const [name,patch,reason] of [['source',{expectedSource:'bad'},/source identity/],['rom',{expectedRom:'bad'},/ROM identity/]]) {
 const q=join(root,'identity-'+name+'.json'),s=join(root,'identity-'+name+'-summary.json');writeFileSync(q,JSON.stringify({schema:'molten-capture-request@1',target:'xbox360',exact:false,entry,rom:xex,tester:join(testers,'xenia_capture'),scratch:scope,output:join(root,'identity-'+name),at:[0],...patch}))
 const p=spawnSync('node',[runner,q,s],{env,encoding:'utf8',timeout:30000});assert.notEqual(p.status,0);assert.match(JSON.parse(readFileSync(s)).errors[0],reason)
}
const alias=join(root,'altered-alias');copyFileSync(join(testers,'xenia_capture'),alias);copyFileSync(join(testers,'xenia_capture.json'),alias+'.json');appendFileSync(alias,'x')
const badAlias=join(root,'bad-alias.json'),badAliasSummary=join(root,'bad-alias-summary.json')
writeFileSync(badAlias,JSON.stringify({schema:'molten-capture-request@1',target:'xbox360',exact:false,entry,rom:xex,tester:alias,scratch:scope,output:join(root,'bad-alias'),at:[0]}))
const bad=spawnSync('node',[runner,badAlias,badAliasSummary],{env,encoding:'utf8',timeout:30000});assert.notEqual(bad.status,0);assert.match(JSON.parse(readFileSync(badAliasSummary)).errors[0],/alias does not match/)
const collision=join(root,'collision.json'),collisionSummary=join(root,'collision-summary.json'),original=hash(shot.frames[0].path)
writeFileSync(collision,JSON.stringify({schema:'molten-capture-request@1',target:'xbox360',exact:false,entry,rom:xex,tester:join(testers,'xenia_capture'),scratch:scope,output:join(root,'shot'),at:[10]}))
const collided=spawnSync('node',[runner,collision,collisionSummary],{env,encoding:'utf8',timeout:30000});assert.notEqual(collided.status,0);assert.match(JSON.parse(readFileSync(collisionSummary)).errors[0],/already exists/);assert.equal(hash(shot.frames[0].path),original)
assert.match(call('timeout','shot',['--at','1000000'],false,{KEEL_CAPTURE_XENIA_BRIDGE_TIMEOUT_MS:'1'}).errors[0],/timed out|interrupted/)
const stage=process.env.KEEL_CAPTURE_XENIA_WINDOWS_STAGE,signalRequest=join(root,'interrupt.json'),signalSummary=join(root,'interrupt-summary.json')
assert.deepEqual(readdirSync(stage),[])
writeFileSync(signalRequest,JSON.stringify({schema:'molten-capture-request@1',target:'xbox360',exact:false,entry,rom:xex,tester:join(testers,'xenia_capture'),scratch:scope,output:join(root,'interrupted'),at:[1000000]}))
const child=spawn('node',[runner,signalRequest,signalSummary],{env,stdio:'ignore'});let ready=false
for(let i=0;i<400&&!ready;i++){for(const name of readdirSync(stage)) if(existsSync(join(stage,name,'ready.json'))) ready=true;if(!ready)await new Promise(r=>setTimeout(r,50))}
assert(ready,'bridge did not start its owned Windows runner');child.kill('SIGTERM')
const status=await Promise.race([new Promise(r=>child.once('close',r)),new Promise((_,reject)=>{const t=setTimeout(()=>reject(Error('interrupted bridge did not finish')),40000);t.unref()})])
const interrupted=JSON.parse(readFileSync(signalSummary));assert.notEqual(status,0);assert.match(interrupted.errors[0],/SIGTERM|interrupted/);assert.equal(interrupted.tickDomain,'xenia-d3d12-guest-presentation')
assert.deepEqual(readdirSync(stage),[],'bridge stage remains after interruption');assert(!readdirSync(scope).some(x=>x.startsWith('keel-xenia-request-')))
assert.equal(hash(core),coreBefore);assert.deepEqual(readFileSync(core+'.json'),receiptBefore)
console.log('WSL Xenia automatic alias, Molten shots, decoded APNG, identities, refusals and capture scratch pass')
console.log(JSON.stringify({rom:shot.rom,tester:shot.tester,frames:shot.frames.map(f=>hash(f.path)),clip:hash(record.clip)}))
