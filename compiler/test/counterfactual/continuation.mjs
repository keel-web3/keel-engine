// Continue native.mjs's real App gate without rebuilding its verified artifacts.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

const [engineArg, firstArg, outArg] = process.argv.slice(2)
if (!engineArg || !firstArg || !outArg || process.argv.length !== 5) throw Error('usage: node continuation.mjs ENGINE NATIVE_01 NEW_OUTPUT')
const engine=resolve(engineArg), first=resolve(firstArg), out=resolve(outArg)
mkdirSync(out)
const oldResult=JSON.parse(readFileSync(join(first,'result.json'))); assert.equal(oldResult.status,'passed')
const build=oldResult.builds.find(x=>x.name==='comment'); assert.ok(build)
const original=readFileSync(join(first,'original.tape')), old=Object.fromEntries(original.toString().trim().split('\n').filter(x=>/^(source|render) /.test(x)).map(x=>x.split(' ')))
const newId=Object.fromEntries(readFileSync(join(first,'comment-identity.tape'),'utf8').trim().split('\n').filter(x=>/^(source|render) /.test(x)).map(x=>x.split(' ')))
const sha=b=>createHash('sha256').update(b).digest('hex'), {open}=await import(pathToFileURL(join(engine,'native/platform/desktop/tools/editor_link.mjs')).href)
const apps=[], env={...process.env,KEEL_ENGINE:engine,KEEL_NO_REPLAY:'1',KEEL_ACTIVITY_DIR:join(out,'activity'),XDG_CONFIG_HOME:join(out,'config'),XDG_CACHE_HOME:join(out,'cache')}
const openApp=async name => { const app=await open(build.exe,{frames:join(out,`${name}.frames`),args:['--record'],env:{...env,KEEL_SAVE_DIR:join(out,`${name}-saves`)},timeout:120000});apps.push(app);app.send('p 1');await app.go(0);await app.ask('record off',/^Recording off/);await app.ask('record on',/^Recording on/);return app }
const json=s=>JSON.parse(s.slice(s.indexOf('{'))), say=(app,line,re)=>app.ask(line,re,60000)
const run=async(app,args,n)=>{const result=json(await say(app,`engine ${JSON.stringify({command:'engine.counterfactual',run:n,args})}`,/^engine \{/));assert.equal(result.schema,'keel-counterfactual-response@1');return result}
const args={schema:'keel-counterfactual-request@1',tape:join(first,'original.tape'),tapeSha256:sha(original),oldSource:old.source,oldRender:old.render,newSource:newId.source,newRender:newId.render,levelSha256:build.levelSha256,inputContract:oldResult.binding.result.inputContract,tick:215,pause:false}
const receipt={schema:'counterfactual-continuation@1',sourceTapeSha256:sha(original)}
try {
 const guard=await openApp('guards'); const guardBefore=await say(guard,'d',/^tick /)
 const sourceTapeReply=await say(guard,`l ${args.tape}`,/^Couldn't open the tape/);assert.match(sourceTapeReply,/source digest/)
 const renderTapePath=join(out,'tape-bad-render.tape');writeFileSync(renderTapePath,original.toString().replace(/^source .*$/m,`source ${newId.source}`).replace(/^render .*$/m,`render ${'0'.repeat(64)}`))
 const renderTapeReply=await say(guard,`l ${renderTapePath}`,/^Couldn't open the tape/);assert.match(renderTapeReply,/render source digest/);assert.equal(await say(guard,'d',/^tick /),guardBefore)
 receipt.tapeRefusals={source:sourceTapeReply,render:renderTapeReply}
 const early=await openApp('earlier')
 const earlyResult=await run(early,{...args,tick:50,pause:true},0)
 assert.equal(earlyResult.ok,true,JSON.stringify(earlyResult));assert.equal(earlyResult.result.tick,50);assert.equal(earlyResult.result.paused,true)
 const earlyTape=join(out,'earlier.tape');assert.match(await say(early,`w ${earlyTape}`,/^(Saved|Couldn't save) the tape/),/^Saved/)
 const earlyText=readFileSync(earlyTape,'utf8');assert.match(earlyText,/^proof false$/m)
 const expand=text=>text.split('\n').filter(x=>x.startsWith('r ')).flatMap(x=>{const [_,n,...pad]=x.split(' ');return Array(Number(n)).fill(pad.join(' '))})
 const taps=text=>text.split('\n').filter(x=>x.startsWith('c ') && Number(x.split(' ')[1])<50)
 assert.deepEqual(expand(earlyText),expand(original.toString()).slice(0,50));assert.deepEqual(taps(earlyText),taps(original.toString()))
 receipt.earlier=earlyResult;receipt.earlierTapeSha256=sha(earlyText)
 const app=await openApp('running')
 const missing=original.toString().replace(/^source .*\n/m,''); const missingPath=join(out,'missing-source.tape');writeFileSync(missingPath,missing)
 const refusal=await run(app,{...args,tape:missingPath,tapeSha256:sha(missing)},1)
 assert.equal(refusal.ok,false);assert.match(refusal.error,/source digest is missing/);assert.equal(refusal.candidateDiscardRequired,false); assert.equal(app.frame().tick,0)
 const result=await run(app,args,2); assert.equal(result.ok,true,JSON.stringify(result)); assert.equal(result.result.tick,215);assert.equal(result.result.paused,false);assert.equal(result.result.proof,false)
 let current=app.frame(); for(let i=0;i<20 && current.tick<=215;i++) current=await app.until(current.frame+1)
 assert.ok(current.tick>215,'running policy advances after acknowledgement')
 app.send('p 1'); await app.until(app.frame().frame+3)
 const tape=join(out,'running.tape');assert.match(await say(app,`w ${tape}`,/^(Saved|Couldn't save) the tape/),/^Saved/);assert.match(readFileSync(tape,'utf8'),/^proof false$/m)
 assert.match(await say(app,'record off',/^Recording off/),/^Recording off/)
 const firstState=join(out,'without-recording.state');assert.match(await say(app,`S ${firstState}`,/^(Saved|Couldn't save) the state/),/^Saved/)
 const state1=JSON.parse(readFileSync(firstState,'utf8'));assert.equal(state1.proof,false);assert.match(state1.tape,/^proof false$/m)
 const restored=await openApp('restored'); const before=await say(restored,'d',/^tick /)
 const badSource=join(out,'state-bad-source.state');writeFileSync(badSource,JSON.stringify({...state1,source:'0'.repeat(64)}))
 const sourceReply=await say(restored,`L ${badSource}`,/^(Loaded|Refused) the state/);assert.match(sourceReply,/^Refused.*sources whose sha256/);assert.equal(await say(restored,'d',/^tick /),before)
 const badRender=join(out,'state-bad-render.state');writeFileSync(badRender,JSON.stringify({...state1,tape:state1.tape+`render ${'0'.repeat(64)}\n`}))
 const renderReply=await say(restored,`L ${badRender}`,/^(Loaded|Refused) the state/);assert.match(renderReply,/^Refused.*render source digest/);assert.equal(await say(restored,'d',/^tick /),before)
 receipt.stateRefusals={source:sourceReply,render:renderReply}
 assert.match(await say(restored,`L ${firstState}`,/^(Loaded|Refused) the state/),/^Loaded/)
 const secondState=join(out,'reloaded.state');assert.match(await say(restored,`S ${secondState}`,/^(Saved|Couldn't save) the state/),/^Saved/)
 const state2=JSON.parse(readFileSync(secondState,'utf8'));assert.equal(state2.proof,false);assert.match(state2.tape,/^proof false$/m)
 receipt.status='passed';receipt.refusal=refusal;receipt.result=result;receipt.observedTick=current.tick;receipt.firstStateSha256=sha(readFileSync(firstState));receipt.secondStateSha256=sha(readFileSync(secondState));writeFileSync(join(out,'result.json'),JSON.stringify(receipt,null,2)+'\n');console.log('PASS running policy, missing source refusal and recording-off state lineage')
} catch(e) { receipt.status='failed';receipt.error=String(e.stack||e);writeFileSync(join(out,'result.json'),JSON.stringify(receipt,null,2)+'\n');throw e }
finally { for(const app of apps) await app.close() }
