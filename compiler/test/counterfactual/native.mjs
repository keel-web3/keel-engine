// Real normal-built desktop Apps. Run on the owned yuna stage, never against an accepted editor App.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, statfsSync, writeFileSync } from 'node:fs'
import { loadavg } from 'node:os'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

const [engineArg, moltenArg, rootArg] = process.argv.slice(2)
if (!engineArg || !moltenArg || !rootArg || process.argv.length !== 5) throw Error('usage: node native.mjs ENGINE MOLTEN OWNED_ROOT')
const engine=resolve(engineArg), molten=resolve(moltenArg), root=resolve(rootArg)
const { open } = await import(pathToFileURL(join(engine,'native/platform/desktop/tools/editor_link.mjs')).href)
const hash = b => createHash('sha256').update(b).digest('hex')
const fileHash = p => hash(readFileSync(p))
const records = raw => Object.fromEntries(raw.toString().trim().split('\n').filter(s=>/^(source|render) /.test(s)).map(s=>s.split(' ')))
const inputLines = raw => raw.toString().trim().split('\n').filter(s=>/^(keel-tape|r |c |start |level )/.test(s)).join('\n')
const apps=[], proof={schema:'counterfactual-native-test@1',engine,compiler:molten,compilerSha256:fileHash(molten),builds:[],cases:[]}
mkdirSync(root,{recursive:true})
const save = () => writeFileSync(join(root,'result.json'),JSON.stringify(proof,null,2)+'\n')
const env={...process.env, KEEL_ENGINE:engine, KEEL_JOBS:'2', KEEL_DESKTOP_BUILD:process.env.E4_REPLAY_CACHE || join(root,'build-cache'), TMPDIR:join(root,'tmp'), KEEL_ACTIVITY_DIR:join(root,'activity'), XDG_CONFIG_HOME:join(root,'config'), XDG_CACHE_HOME:join(root,'cache'), KEEL_NO_REPLAY:'1'}
mkdirSync(env.TMPDIR,{recursive:true})
const builds={}
const build = (name, edit) => {
  for (;;) {
    const fs=statfsSync(root,{bigint:true}), available=fs.bavail*fs.bsize, load=loadavg()[0]
    const preflight={name,availableBytes:String(available),load,jobs:2}; (proof.preflights??=[]).push(preflight); save(); console.log('preflight',JSON.stringify(preflight))
    if (available>=17n*1024n**3n && load<=40) break
    Atomics.wait(new Int32Array(new SharedArrayBuffer(4)),0,0,30000)
  }
  const dir=join(root,name), src=join(dir,'field.mol'), level=join(dir,'field.level.json'), out=join(dir,'out')
  mkdirSync(dir,{recursive:true}); let text=readFileSync(join(engine,'compiler/test/shapes/field.mol'),'utf8'); text=edit(text)
  writeFileSync(src,text); copyFileSync(join(engine,'compiler/test/shapes/field.level.json'),level)
  const args=['build','--target','steam-mac','--play',src,'-o',out,'--json']
  const r=spawnSync(molten,args,{cwd:dir,env,encoding:'utf8',timeout:1800000,maxBuffer:8*1024*1024})
  writeFileSync(join(root,`build-${name}.stdout`),r.stdout??''); writeFileSync(join(root,`build-${name}.stderr`),r.stderr??'')
  assert.equal(r.status,0,`${name} build: ${r.error||r.stderr||r.stdout}`)
  const exe=join(out,'KEEL.app/Contents/MacOS/KEEL'); const result={name,dir,src,level,exe,sourceSha256:fileHash(src),levelSha256:fileHash(level),exeSha256:fileHash(exe),argv:args}; proof.builds.push(result); save(); return result
}
const say=(app,line,re)=>app.ask(line,re,60000)
const step=async (app,target) => { while (app.frame().tick < target) { const f=app.frame(); app.send('n'); await app.until(f.frame,f.tick+1,60000) } assert.equal(app.frame().tick,target) }
const start=async (name,build) => {
 const app=await open(build.exe,{frames:join(root,`${name}.frames`),args:['--record'],env:{...env,KEEL_SAVE_DIR:join(root,`${name}-saves`)},timeout:120000}); apps.push(app)
 app.send('p 1'); await app.go(0); await say(app,'record off',/^Recording off/); await say(app,'record on',/^Recording on/); return app
}
const state=async app => { const d=await say(app,'d',/^tick /); const objects=JSON.parse((await say(app,'objects',/^objects /)).slice(8)); delete objects.frame; return {d,objects} }
const prepareInputs=async app => {
 app.send('k 1 Right'); await app.until(app.frame().frame+2); await step(app,5); app.send('k 0 Right'); await app.until(app.frame().frame+2)
 await step(app,10); app.send('c 0.5 0.5'); await app.until(app.frame().frame+2); await step(app,215)
}
const saveTape=async (app,name) => { const path=join(root,`${name}.tape`); const reply=await say(app,`w ${path}`,/^(Saved|Couldn't save) the tape/); assert.match(reply,/^Saved/); return {path,raw:readFileSync(path)} }
const parsed=line=>JSON.parse(line.slice(line.indexOf('{')))
const identity=async (app,name) => { const saved=await saveTape(app,`${name}-identity`); const value=records(saved.raw); assert.match(value.source,/^[0-9a-f]{64}$/); assert.match(value.render,/^[0-9a-f]{64}$/); return value }
const session=async(app,run,tape)=>parsed(await say(app,`engine ${JSON.stringify({command:'engine.replaySession',run,args:{schema:'keel-replay-session-request@1',...(tape?{tape}:{})}})}`,/^engine \{/))
const ask=async (app,args,run) => { const result=parsed(await say(app,`engine ${JSON.stringify({command:'engine.counterfactual',run,args})}`,/^engine \{/)); assert.equal(result.schema,'keel-counterfactual-response@1'); return result }
try {
 builds.old=build('old',x=>x)
 builds.comment=build('comment',x=>x+'\n// counterfactual comment\n')
 builds.semantic=build('semantic',x=>x.replace('age = age + 1','age = age + 2'))
 assert.notEqual(builds.semantic.sourceSha256,builds.old.sourceSha256)
 const old=await start('old-app',builds.old); await prepareInputs(old)
 const ordinary=await saveTape(old,'ordinary'); assert.doesNotMatch(ordinary.raw.toString(),/^level /m)
 const exportPath=join(root,'original.tape'), bound=await session(old,800,exportPath); assert.equal(bound.ok,true,JSON.stringify(bound)); const original={path:exportPath,raw:readFileSync(exportPath)}, oldId=records(original.raw), oldState=await state(old), oldHash=hash(original.raw); assert.equal(bound.result.tapeSha256,oldHash); assert.match(original.raw.toString(),/^level /m); proof.binding=bound
 assert.match(original.raw.toString(),/^c 10 /m); assert.match(original.raw.toString(),/^r [^\n]* 1 0 0 0$/m)
 const stable=async()=>{assert.deepEqual(await state(old),oldState);assert.equal(fileHash(original.path),oldHash);assert.equal(fileHash(builds.old.exe),builds.old.exeSha256);assert.equal(fileHash(builds.old.level),builds.old.levelSha256)}
 const reference=await start('semantic-reference',builds.semantic); await prepareInputs(reference); const freshState=await state(reference)
 const candidates={}
 for (const name of ['comment','semantic']) {
  const app=await start(`${name}-candidate`,builds[name]); const id=await identity(app,name), descriptor=await session(app,801); assert.equal(descriptor.ok,true); assert.equal(descriptor.result.inputContract,bound.result.inputContract)
  const args={schema:'keel-counterfactual-request@1',tape:original.path,tapeSha256:oldHash,oldSource:oldId.source,oldRender:oldId.render,newSource:id.source,newRender:id.render,levelSha256:bound.result.levelSha256,inputContract:bound.result.inputContract,tick:215,pause:true}
  candidates[name]={app,id,args}
 }
 const candidate=candidates.comment.app, initial=await state(candidate), args=candidates.comment.args
 const reject=async (name,change,needle) => {
  const a={...args,...change}, before=await state(candidate), r=await ask(candidate,a,proof.cases.length+1)
  assert.equal(r.ok,false,name); assert.match(r.error,needle,name); assert.equal(r.candidateDiscardRequired,false,name); assert.deepEqual(await state(candidate),before,name); await stable()
  proof.cases.push({name,request:a,response:r}); save()
 }
 await reject('bad tape hash',{tapeSha256:'0'.repeat(64)},/SHA-256/)
 await reject('bad old source',{oldSource:'0'.repeat(64)},/provenance/)
 await reject('bad old render',{oldRender:'0'.repeat(64)},/provenance/)
 await reject('bad new source',{newSource:'0'.repeat(64)},/candidate source or render/)
 await reject('bad new render',{newRender:'0'.repeat(64)},/candidate source or render/)
 await reject('bad level',{levelSha256:'0'.repeat(64)},/level/)
 await reject('bounds',{tick:216},/beyond/)
 await reject('unsupported schema',{schema:'keel-counterfactual-request@9'},/schema/)
 const variant=async (name,raw,needle) => { const path=join(root,`${name}.tape`); writeFileSync(path,raw); await reject(name,{tape:path,tapeSha256:hash(raw)},needle) }
 await variant('missing-render',original.raw.toString().replace(/^render .*\n/m,''),/provenance/)
 await variant('different-seed',original.raw.toString().replace(/^keel-tape 1 [0-9]+/m,'keel-tape 1 4294967295'),/seed differs/)
 const alienStart='[{"frame":0,"set":"input.other","value":1}]'
 await variant('different-start',original.raw.toString().replace(/^start .*\n/m,`start ${hash(alienStart)} ${Buffer.from(alienStart).toString('hex')}\n`),/frame-zero/)
 const alienLevel='{}'; await variant('different-level',original.raw.toString().replace(/^level .*$/m,`level ${hash(alienLevel)} ${Buffer.from(alienLevel).toString('hex')}`),/level/)
 await variant('ordinary-without-level',ordinary.raw,/effective level/)
 await reject('different-input-contract',{inputContract:'0'.repeat(64)},/input contract/)
 await variant('unknown-tuning',original.raw.toString()+'v speed 2\n',/recorded tuning was refused/)
 await variant('unsized-tap',original.raw.toString()+'c 3 1 1\n',/picture size/)
 await variant('target-tap',original.raw.toString()+'c 215 1 1 1280 720\n',/target tick/)
 assert.deepEqual(await state(candidate),initial)
 const badLoad=await say(candidate,`l ${original.path}`,/^Couldn't open the tape/); assert.match(badLoad,/source digest/); await stable()
 const renderOnly=join(root,'mismatched-render.tape'); writeFileSync(renderOnly,original.raw.toString().replace(/^source .*$/m,`source ${candidates.comment.id.source}`).replace(/^render .*$/m,`render ${'0'.repeat(64)}`))
 const badRender=await say(candidate,`l ${renderOnly}`,/^Couldn't open the tape/); assert.match(badRender,/render source digest/); await stable()
 for (const name of ['comment','semantic']) {
  const {app,args:a}=candidates[name], result=await ask(app,a,100+proof.cases.length)
  assert.equal(result.ok,true,JSON.stringify(result)); assert.equal(result.result.tick,215); assert.equal(result.result.paused,true); assert.equal(result.result.proof,false)
  const prefix=original.raw.toString().replace(/^source .*\n/m,'').replace(/^render .*\n/m,''); assert.equal(result.result.inputPrefixSha256,hash(`keel-counterfactual-prefix@1\n${bound.result.inputContract}\n${prefix}`))
  const now=await state(app), tape=await saveTape(app,`${name}-result`)
  assert.match(tape.raw.toString(),/^proof false$/m); assert.equal(inputLines(tape.raw),inputLines(ordinary.raw))
  if (name==='semantic') assert.equal(now.d,freshState.d,'changed game must match independent fresh input run')
  proof.cases.push({name,request:a,response:result,state:now,resultTapeSha256:hash(tape.raw)}); save(); await stable()
 }
 assert.notEqual(proof.cases.at(-1).state.d,oldState.d,'semantic edit changes new digest')
 assert.equal(proof.cases.at(-1).response.result.inputPrefixSha256,proof.cases.at(-2).response.result.inputPrefixSha256)
 const saved=await saveTape(candidates.semantic.app,'proof-again'); const reopened=await start('semantic-reopen',builds.semantic)
 assert.match(await say(reopened,`l ${saved.path}`,/^Opened the tape/),/^Opened/); await reopened.go(215)
 const after=await saveTape(reopened,'proof-reloaded'); assert.match(after.raw.toString(),/^proof false$/m)
 const stateFile=join(root,'unproven.state'); assert.match(await say(reopened,`S ${stateFile}`,/^(Saved|Couldn't save) the state/),/^Saved/)
 const stateReload=await start('semantic-state-reopen',builds.semantic); assert.match(await say(stateReload,`L ${stateFile}`,/^(Loaded|Refused) the state/),/^Loaded/)
 const fromState=await saveTape(stateReload,'proof-state-reloaded'); assert.match(fromState.raw.toString(),/^proof false$/m)
 await stable(); proof.originalTapeSha256=oldHash; proof.oldState=oldState; proof.freshSemantic=freshState; proof.status='passed'; save(); console.log('PASS real native counterfactual replay, strict refusals and proof lineage')
} catch(e) { proof.status='failed'; proof.error=String(e.stack||e); save(); throw e }
finally { for(const app of apps) await app.close() }
