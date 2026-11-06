// Real generated game and plain native host, with scoped host fault/binding injections.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, statfsSync, writeFileSync } from 'node:fs'
import { loadavg } from 'node:os'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
const [engineArg,moltenArg,rootArg]=process.argv.slice(2)
if (!engineArg||!moltenArg||!rootArg||process.argv.length!==5) throw Error('usage: node failure.mjs ENGINE MOLTEN OWNED_ROOT')
const engine=resolve(engineArg),molten=resolve(moltenArg),root=resolve(rootArg),hash=b=>createHash('sha256').update(b).digest('hex')
const {open}=await import(pathToFileURL(join(engine,'native/platform/desktop/tools/editor_link.mjs')).href)
const apps=[],receipt={schema:'counterfactual-fault-test@1',compilerSha256:hash(readFileSync(molten)),builds:[],cases:[]}
mkdirSync(root,{recursive:true})
const env={...process.env,KEEL_ENGINE:engine,KEEL_JOBS:'2',KEEL_DESKTOP_BUILD:process.env.E4_REPLAY_CACHE||join(root,'build-cache'),TMPDIR:join(root,'tmp'),KEEL_ACTIVITY_DIR:join(root,'activity'),XDG_CONFIG_HOME:join(root,'config'),XDG_CACHE_HOME:join(root,'cache'),KEEL_NO_REPLAY:'1',CPLUS_INCLUDE_PATH:join(engine,'native/keel/include')+(process.env.CPLUS_INCLUDE_PATH?':'+process.env.CPLUS_INCLUDE_PATH:'')}
mkdirSync(env.TMPDIR,{recursive:true})
const save=()=>writeFileSync(join(root,'result.json'),JSON.stringify(receipt,null,2)+'\n')
const build=(name,comment)=>{
 for(;;){const f=statfsSync(root,{bigint:true}),available=f.bavail*f.bsize,load=loadavg()[0];console.log('preflight',name,String(available),load);if(available>=17n*1024n**3n&&load<=40)break;Atomics.wait(new Int32Array(new SharedArrayBuffer(4)),0,0,30000)}
 const dir=join(root,name),entry=join(dir,'field.mol'),level=join(dir,'field.level.json'),out=join(dir,'out');mkdirSync(dir,{recursive:true})
 const source=readFileSync(join(engine,'compiler/test/shapes/field.mol'),'utf8')+(comment?'\n// new source\n':'');writeFileSync(entry,source);const scene=JSON.parse(readFileSync(join(engine,'compiler/test/shapes/field.level.json')));scene.things=scene.things.filter(x=>x.kind==='Crate');writeFileSync(level,JSON.stringify(scene))
 const plain=readFileSync(join(engine,'native/platform/ios/src/plain.app.cpp'),'utf8')
 const host=plain.replace('#undef main', '#undef main\n#undef MOLTEN_LEVEL_SHAPES\n#undef MOLTEN_LEVEL_GENS\n#undef MOLTEN_SHAPE_TURNS').replace('#if defined(KEEL_APP_PLAY_TAPES) && defined(MOLTEN_LEVEL_DRAWN)', '#if defined(KEEL_APP_PLAY_TAPES)').replace('std::string error() const override {','std::string error() const override {\n    if (std::getenv("E4_REPLAY_TEST_ERROR") && game_.frame >= 50) return "injected late app error";').replace('std::vector<TouchButton> buttons() const override { return {}; }','std::vector<TouchButton> buttons() const override { if (std::getenv("E4_REPLAY_TEST_BINDING")) return {{"fixture", 0, 0, 1, 1, 1, "Q", "a"}}; return {}; }')
 assert.notEqual(host,plain);writeFileSync(join(dir,'field.app.cpp'),host)
 const argv=['build','--target','steam-mac','--play',entry,'-o',out,'--json'],r=spawnSync(molten,argv,{cwd:dir,env,encoding:'utf8',timeout:1800000,maxBuffer:8*1024*1024})
 writeFileSync(join(root,`build-${name}.stdout`),r.stdout||'');writeFileSync(join(root,`build-${name}.stderr`),r.stderr||'');assert.equal(r.status,0,`${name}: ${r.error||r.stderr||r.stdout}`)
 const exe=join(out,'KEEL.app/Contents/MacOS/KEEL'),b={name,entry,level,exe,argv,sourceSha256:hash(source),hostSha256:hash(host),levelSha256:hash(readFileSync(level)),exeSha256:hash(readFileSync(exe))};receipt.builds.push(b);save();return b
}
const say=(app,line,re)=>app.ask(line,re,60000),json=s=>JSON.parse(s.slice(s.indexOf('{')))
const start=async(name,b,extra={})=>{const app=await open(b.exe,{frames:join(root,`${name}.frames`),args:['--record'],env:{...env,...extra,KEEL_SAVE_DIR:join(root,`${name}-saves`)},timeout:120000});apps.push(app);app.send('p 1');await app.go(0);await say(app,'record off',/^Recording off/);await say(app,'record on',/^Recording on/);assert.match(await say(app,'seed 7',/^Seeded /),/^Seeded 7/);return app}
const state=async app=>{const d=await say(app,'d',/^tick /),objects=json(await say(app,'objects',/^objects /));delete objects.frame;return {d,objects}}
const session=async(app,run,tape)=>json(await say(app,`engine ${JSON.stringify({command:'engine.replaySession',run,args:{schema:'keel-replay-session-request@1',...(tape?{tape}:{})}})}`,/^engine \{/))
const replay=async(app,run,args)=>json(await say(app,`engine ${JSON.stringify({command:'engine.counterfactual',run,args})}`,/^engine \{/))
try {
 const oldBuild=build('old',false),newBuild=build('new',true),old=await start('old-app',oldBuild)
 while(old.frame().tick<215){const f=old.frame();old.send('n');await old.until(f.frame,f.tick+1,60000)}
 const before=await state(old),path=join(root,'original.tape'),producer=await session(old,1,path);assert.equal(producer.ok,true,JSON.stringify(producer));const original=readFileSync(path);assert.equal(hash(original),producer.result.tapeSha256);assert.equal(producer.result.seed,7);assert.match(original.toString(),/^keel-tape 1 7$/m);assert.match(original.toString(),/^r 215 0 0 0 0 0$/m);assert.doesNotMatch(original.toString(),/^[cv] /m)
 const candidate=await start('candidate',newBuild,{E4_REPLAY_TEST_ERROR:'1'}),candidateDesc=await session(candidate,2)
 const args={schema:'keel-counterfactual-request@1',tape:path,tapeSha256:producer.result.tapeSha256,oldSource:producer.result.source,oldRender:producer.result.render,newSource:candidateDesc.result.source,newRender:candidateDesc.result.render,levelSha256:producer.result.levelSha256,inputContract:producer.result.inputContract,tick:215,pause:true}
 assert.equal(candidateDesc.result.inputContract,producer.result.inputContract);assert.notEqual(candidateDesc.result.render,producer.result.render)
 const bind=await start('different-binding',newBuild,{E4_REPLAY_TEST_BINDING:'1'}),bindDesc=await session(bind,3);assert.notEqual(bindDesc.result.inputContract,producer.result.inputContract)
 const bindBefore=await state(bind),badBind=await replay(bind,4,args);assert.equal(badBind.ok,false);assert.equal(badBind.candidateDiscardRequired,false);assert.match(badBind.error,/input contract/);assert.deepEqual(await state(bind),bindBefore)
 const good=await start('good-candidate',newBuild),goodResult=await replay(good,7,args);assert.equal(goodResult.ok,true,JSON.stringify(goodResult));assert.equal(goodResult.result.tick,215);assert.equal(goodResult.result.proof,false)
 const reference=await start('fresh-reference',newBuild);while(reference.frame().tick<215){const f=reference.frame();reference.send('n');await reference.until(f.frame,f.tick+1,60000)}assert.equal((await state(good)).d,(await state(reference)).d)
 const late=await replay(candidate,5,args);assert.equal(late.ok,false,JSON.stringify(late));assert.equal(late.candidateDiscardRequired,true);assert.match(late.error,/injected late app error/)
 assert.deepEqual(await state(old),before);const after=await session(old,6);assert.deepEqual(after.result,{...producer.result,tapeSha256:null});assert.equal(hash(readFileSync(path)),hash(original));assert.equal(hash(readFileSync(oldBuild.exe)),oldBuild.exeSha256);assert.equal(hash(readFileSync(oldBuild.level)),oldBuild.levelSha256)
 receipt.status='passed';receipt.producer=producer;receipt.candidate=candidateDesc;receipt.binding=bindDesc;receipt.badBinding=badBind;receipt.late=late;receipt.success=goodResult;receipt.oldState=before;receipt.oldSessionAfter=after;save();console.log('PASS actual host binding mismatch and late App error retain accepted world')
} catch(e){receipt.status='failed';receipt.error=String(e.stack||e);save();throw e} finally {for(const app of apps)await app.close()}
