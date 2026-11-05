// Real model- and input-reporting 3DS homebrew on both Azahar models.
import assert from 'node:assert/strict'
import {createHash} from 'node:crypto'
import {spawnSync} from 'node:child_process'
import {mkdirSync,readFileSync,readdirSync,writeFileSync} from 'node:fs'
import {join,resolve} from 'node:path'
const root=resolve(process.argv[2]), runner=resolve(process.argv[3]), scratch=join(root,'e3-model-scratch')
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const rom=join(root,'e3-3ds-fixture/e3-3ds-fixture.3dsx');mkdirSync(scratch,{recursive:true})
function run(req,ok,name) {
 const q=join(root,`e3-${name}.json`),s=join(root,`e3-${name}-summary.json`);writeFileSync(q,JSON.stringify(req))
 const p=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000}),r=JSON.parse(readFileSync(s))
 assert.equal(p.status===0,ok,`${name}: ${p.stderr} ${JSON.stringify(r)}`);assert.equal(r.ok,ok);assert.deepEqual(readdirSync(scratch),[]);return r
}
for(const target of ['3ds','new3ds']) {
 const tape=join(root,`e3-${target}-tape.json`)
 const t={schema:'keel-controller-tape@1',target,rom:'sha256:'+hash(rom),tickDomain:'emulator-video-frame',frames:121,inputs:[{frame:20,buttons:1}]};writeFileSync(tape,JSON.stringify(t))
 const base={schema:'molten-capture-request@1',entry:join(root,'fixture.mol'),target,exact:false,rom,expectedRom:t.rom,tester:join(root,'bin/azahar_v2'),scratch,at:[0,60,120]}
 const a=run({...base,tape,output:join(root,`e3-${target}-on`)},true,target+'-on')
 const b=run({...base,tape,output:join(root,`e3-${target}-repeat`)},true,target+'-repeat')
 const c=run({...base,output:join(root,`e3-${target}-off`)},true,target+'-off')
 assert.equal(a.model,target);assert.equal(a.tickDomain,'emulator-video-frame');assert.equal(a.tapeTickDomain,a.tickDomain)
 assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
 assert.notEqual(hash(a.frames[2].path),hash(c.frames[2].path),'A must change actual game picture')
 for(const [tag,patch,reason] of [['exact',{exact:true},'exact'],['order',{at:[2,1]},'sorted'],['size',{width:320},'native resolution'],['old',{tester:'/bin/true'},'capture extension'],['rom',{expectedRom:'0'.repeat(64)},'ROM identity'],['count',{at:Array.from({length:65},(_,i)=>i)},'64 frames or fields']]) {
  assert.match(run({...base,...patch,output:join(root,`e3-${target}-bad-${tag}`)},false,`${target}-bad-${tag}`).errors[0],new RegExp(reason))
 }
 const other={...t,target:target==='3ds'?'new3ds':'3ds'};writeFileSync(join(root,`e3-${target}-other-tape.json`),JSON.stringify(other))
 assert.match(run({...base,tape:join(root,`e3-${target}-other-tape.json`),output:join(root,`e3-${target}-bad-model`)},false,target+'-bad-model').errors[0],/identity/)
 t.inputs=[{frame:0,buttons:1,axis:1}];writeFileSync(join(root,`e3-${target}-bad-tape.json`),JSON.stringify(t))
 assert.match(run({...base,tape:join(root,`e3-${target}-bad-tape.json`),output:join(root,`e3-${target}-bad-axis`)},false,target+'-bad-axis').errors[0],/tape input/)
 console.log(target,a.frames.map(f=>hash(f.path)),hash(c.frames[2].path))
}
console.log('Azahar real HID, model, repeat, refusals and cleanup pass')
