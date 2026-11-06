// Real native Apps: selected replay has a cue, while both editor Apps use manual Play.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, statfsSync, writeFileSync } from 'node:fs'
import { loadavg } from 'node:os'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
const [engineArg, moltenArg, rootArg] = process.argv.slice(2)
if (!engineArg || !moltenArg || !rootArg || process.argv.length !== 5) throw Error('usage: node manual-tuning.mjs ENGINE MOLTEN OWNED_ROOT')
const engine=resolve(engineArg), molten=resolve(moltenArg), root=resolve(rootArg)
const { open }=await import(pathToFileURL(join(engine,'native/platform/desktop/tools/editor_link.mjs')).href)
const hash=b=>createHash('sha256').update(b).digest('hex'), apps=[]
mkdirSync(root,{recursive:true})
const env={...process.env,KEEL_ENGINE:engine,KEEL_JOBS:'2',KEEL_DESKTOP_BUILD:process.env.E4_REPLAY_CACHE||join(root,'build-cache'),TMPDIR:join(root,'tmp'),KEEL_ACTIVITY_DIR:join(root,'activity'),XDG_CONFIG_HOME:join(root,'config'),XDG_CACHE_HOME:join(root,'cache'),KEEL_NO_REPLAY:'1'}
mkdirSync(env.TMPDIR,{recursive:true})
const receipt={schema:'counterfactual-manual-tuning-test@1',compilerSha256:hash(readFileSync(molten)),builds:[],cases:[]}
const save=()=>writeFileSync(join(root,'result.json'),JSON.stringify(receipt,null,2)+'\n')
const build=(name,value)=>{
 for (;;) { const fs=statfsSync(root,{bigint:true}),available=fs.bavail*fs.bsize,load=loadavg()[0];(receipt.preflights??=[]).push({name,availableBytes:String(available),load,jobs:2});save();console.log('preflight',name,String(available),load);if(available>=17n*1024n**3n&&load<=40) break;Atomics.wait(new Int32Array(new SharedArrayBuffer(4)),0,0,30000) }
 const dir=join(root,name),entry=join(dir,'field.mol'),level=join(dir,'field.level.json'),out=join(dir,'out');mkdirSync(join(dir,'replays'),{recursive:true})
 const source=`module field\n\nuse stubs\n\nlevel "field.level.json"\n\nconst FIRST_WAVE: u32 = ${value}\n\nkind Crate {\n  key id: u32\n  in x: i32\n  in y: i32\n  var age: u32 = 0\n  rule grow {\n    age = age + FIRST_WAVE\n    if input.pad == 1 {\n      age = age + 1\n    }\n  }\n}\n`+(name==='new'?'\n// source-only edit after numeric Apply\n':'')
 writeFileSync(entry,source);copyFileSync(join(engine,'compiler/test/shapes/field.level.json'),level)
 writeFileSync(join(dir,'stubs.mol'),'module stubs\n\nstub const input.pad: u8\n')
 writeFileSync(join(dir,'molten.json'),JSON.stringify({schema:'molten-project@2',name:'manual-tuning',title:'Manual tuning',entry:'field.mol',replay:'replays/cue.replay.json'}))
 writeFileSync(join(dir,'replays/cue.replay.json'),JSON.stringify({schema:'molten-replay@1',entry:'../field.mol',seed:7,frames:30,inputs:[{frame:0,set:'input.pad',value:1}]}))
 const args=['build','--target','steam-mac','--play',entry,'-o',out,'--json'],r=spawnSync(molten,args,{cwd:dir,env,encoding:'utf8',timeout:1800000,maxBuffer:8*1024*1024})
 writeFileSync(join(root,`build-${name}.stdout`),r.stdout||'');writeFileSync(join(root,`build-${name}.stderr`),r.stderr||'');assert.equal(r.status,0,`${name} build: ${r.error||r.stderr||r.stdout}`)
 const cue=JSON.parse(readFileSync(join(out,'start.json')));assert.ok(cue.inputs.length>0 && cue.inputs[0].frame===0)
 const exe=join(out,'KEEL.app/Contents/MacOS/KEEL'),b={name,entry,level,exe,argv:args,sourceSha256:hash(source),levelSha256:hash(readFileSync(level)),exeSha256:hash(readFileSync(exe)),cue};receipt.builds.push(b);save();return b
}
const say=(app,line,re)=>app.ask(line,re,60000), parsed=x=>JSON.parse(x.slice(x.indexOf('{')))
const session=async(app,n,tape)=>{const args={schema:'keel-replay-session-request@1',...(tape?{tape}:{})};const r=parsed(await say(app,`engine ${JSON.stringify({command:'engine.replaySession',run:n,args})}`,/^engine \{/));assert.equal(r.schema,'keel-replay-session-response@1');return r}
const replay=async(app,n,args)=>{const r=parsed(await say(app,`engine ${JSON.stringify({command:'engine.counterfactual',run:n,args})}`,/^engine \{/));assert.equal(r.schema,'keel-counterfactual-response@1');return r}
const state=async app=>{const d=await say(app,'d',/^tick /),objects=parsed(await say(app,'objects',/^objects /));delete objects.frame;return {d,objects}}
const start=async(name,b)=>{const app=await open(b.exe,{frames:join(root,`${name}.frames`),args:['--record'],env:{...env,KEEL_SAVE_DIR:join(root,`${name}-saves`)},timeout:120000});apps.push(app);app.send('p 1');await app.go(0);await say(app,'record off',/^Recording off/);await say(app,'record on',/^Recording on/);const before=await session(app,901);assert.notEqual(before.result.seed,12345);assert.match(await say(app,'seed 12345',/^Seeded /),/^Seeded 12345/);const after=await session(app,902);assert.equal(after.result.seed,12345);return app}
const step=async(app,tick)=>{while(app.frame().tick<tick){const f=app.frame();app.send('n');await app.until(f.frame,f.tick+1,60000)}assert.equal(app.frame().tick,tick)}
const tape=async(app,name)=>{const file=join(root,`${name}.tape`);assert.match(await say(app,`w ${file}`,/^(Saved|Couldn't save) the tape/),/^Saved/);return {file,raw:readFileSync(file)}}
try {
 const oldBuild=build('old',960),newBuild=build('new',100),old=await start('old-app',oldBuild)
 const tuned=await say(old,'v FIRST_WAVE 100',/^(Tuned|Refused) /);assert.match(tuned,/^Tuned/);await old.go(0);await step(old,215)
 const ordinary=await tape(old,'ordinary'),oldState=await state(old),exportFile=join(root,'original.tape'),binding=await session(old,1,exportFile),original={file:exportFile,raw:readFileSync(exportFile)}
 assert.equal(binding.ok,true,JSON.stringify(binding));assert.equal(binding.result.tapeSha256,hash(original.raw));assert.equal(binding.result.startSha256,hash('[]'));assert.equal(binding.result.levelSha256,oldBuild.levelSha256);assert.equal(binding.result.tick,215);assert.equal(binding.result.paused,true);assert.ok(binding.result.tunings.some(x=>x.key.endsWith('.FIRST_WAVE')&&x.value==='100'));assert.match(original.raw.toString(),/^v .*FIRST_WAVE 100$/m)
 const rejectedBinding=await session(old,2,original.file);assert.equal(rejectedBinding.ok,false);assert.match(rejectedBinding.error,/could not export/);assert.deepEqual(await state(old),oldState);assert.equal(hash(readFileSync(original.file)),hash(original.raw))
 const candidate=await start('candidate',newBuild),candidateStart=await state(candidate),newSession=await session(candidate,3)
 assert.equal(newSession.ok,true);assert.equal(newSession.result.startSha256,hash('[]'));assert.equal(newSession.result.levelSha256,binding.result.levelSha256);assert.equal(newSession.result.seed,binding.result.seed)
 receipt.oldState=oldState;receipt.candidateBefore=candidateStart;save()
 const primed=await start('primed-candidate',newBuild), zero=await tape(primed,'zero-pad')
 const alternate='[{"frame":0,"set":"input.pad","value":1}]', alternatePath=join(root,'alternate-start.tape')
 writeFileSync(alternatePath,zero.raw.toString().replace(/^start .*$/m,`start ${hash(alternate)} ${Buffer.from(alternate).toString('hex')}`))
 assert.match(await say(primed,`l ${alternatePath}`,/^(Opened|Couldn't open) the tape/),/^Opened/)
 const primeBefore=await state(primed), badStart=await replay(primed,4,{schema:'keel-counterfactual-request@1',tape:original.file,tapeSha256:binding.result.tapeSha256,oldSource:binding.result.source,oldRender:binding.result.render,newSource:newSession.result.source,newRender:newSession.result.render,levelSha256:binding.result.levelSha256,inputContract:binding.result.inputContract,tick:215,pause:true})
 assert.equal(badStart.ok,false);assert.equal(badStart.candidateDiscardRequired,false);assert.match(badStart.error,/actual start was changed/);assert.deepEqual(await state(primed),primeBefore);assert.deepEqual(await state(old),oldState);receipt.primedRefusal=badStart;save()
 const reference=await start('fresh-reference',newBuild);await step(reference,215);const fresh=await state(reference)
 const args={schema:'keel-counterfactual-request@1',tape:original.file,tapeSha256:binding.result.tapeSha256,oldSource:binding.result.source,oldRender:binding.result.render,newSource:newSession.result.source,newRender:newSession.result.render,levelSha256:binding.result.levelSha256,inputContract:binding.result.inputContract,tick:215,pause:true}
 const v=original.raw.toString().match(/^v (\S+) 100$/m);assert.ok(v)
 for(const [name,replacement] of [['unknown','v no_such_tunable 100'],['invalid',`v ${v[1]} nope`],['outside-range',`v ${v[1]} 4294967296`]]){
  const bad=original.raw.toString().replace(v[0],replacement),path=join(root,`${name}.tape`);writeFileSync(path,bad)
  const request={...args,tape:path,tapeSha256:hash(bad)},r=await replay(candidate,10+receipt.cases.length,request);assert.equal(r.ok,false);assert.equal(r.candidateDiscardRequired,false);assert.match(r.error,/recorded tuning was refused/);const candidateAfter=await state(candidate),oldAfter=await state(old),candidateDescriptor=await session(candidate,50+receipt.cases.length),oldDescriptor=await session(old,60+receipt.cases.length);assert.deepEqual(candidateAfter,candidateStart);assert.deepEqual(oldAfter,oldState);assert.deepEqual(candidateDescriptor.result,newSession.result);assert.equal(oldDescriptor.result.source,binding.result.source);assert.equal(oldDescriptor.result.levelSha256,binding.result.levelSha256);assert.equal(hash(readFileSync(original.file)),hash(original.raw));assert.equal(hash(readFileSync(oldBuild.exe)),oldBuild.exeSha256);assert.equal(hash(readFileSync(oldBuild.level)),oldBuild.levelSha256);receipt.cases.push({name,request,response:r,candidateAfter,oldAfter,candidateDescriptor,oldDescriptor});save()
 }
 const accepted=await replay(candidate,20,args);assert.equal(accepted.ok,true,JSON.stringify(accepted));assert.equal(accepted.result.tick,215);assert.equal(accepted.result.paused,true);assert.equal(accepted.result.proof,false)
 const actual=await state(candidate);assert.equal(actual.d,fresh.d,'tuned replay matches independently fresh rebuilt source');assert.deepEqual(await state(old),oldState);assert.equal(hash(readFileSync(original.file)),hash(original.raw))
 const persisted=await tape(candidate,'candidate-result');assert.match(persisted.raw.toString(),/^v .*FIRST_WAVE 100$/m);assert.match(persisted.raw.toString(),/^proof false$/m)
 const saved=join(root,'candidate.state');assert.match(await say(candidate,`S ${saved}`,/^(Saved|Couldn't save) the state/),/^Saved/);const stateDoc=JSON.parse(readFileSync(saved));assert.equal(stateDoc.proof,false);assert.match(stateDoc.tape,/^v .*FIRST_WAVE 100$/m)
 const reopened=await start('reopened',newBuild);assert.match(await say(reopened,`L ${saved}`,/^(Loaded|Refused) the state/),/^Loaded/);const again=await tape(reopened,'reopened-result');assert.match(again.raw.toString(),/^v .*FIRST_WAVE 100$/m);assert.match(again.raw.toString(),/^proof false$/m)
 const boundAgain=await session(reopened,30,join(root,'reopened-export.tape'));assert.equal(boundAgain.ok,true);assert.equal(boundAgain.result.tapeSha256,hash(readFileSync(join(root,'reopened-export.tape'))));assert.ok(boundAgain.result.tunings.some(x=>x.key.endsWith('.FIRST_WAVE')&&x.value==='100'))
 receipt.status='passed';receipt.originalTapeSha256=hash(original.raw);receipt.oldSession=binding;receipt.candidateSession=newSession;receipt.forgedDescriptor=rejectedBinding;receipt.accepted=accepted;receipt.actual=actual;receipt.fresh=fresh;receipt.reopenedSession=boundAgain;save();console.log('PASS manual start, typed tuning, bound metadata and proof lineage')
} catch(e){receipt.status='failed';receipt.error=String(e.stack||e);save();throw e} finally {for(const app of apps)await app.close()}
