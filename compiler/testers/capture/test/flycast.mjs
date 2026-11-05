// Real KallistiOS PVR homebrew through Flycast's no-window OpenGL renderer.
import assert from 'node:assert/strict'
import {createHash} from 'node:crypto'
import {spawnSync} from 'node:child_process'
import {mkdirSync,readFileSync,readdirSync,writeFileSync} from 'node:fs'
import {join,resolve} from 'node:path'
const root=resolve(process.argv[2]),runner=resolve(process.argv[3]),scratch=join(root,'scratch')
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
mkdirSync(scratch,{recursive:true})
const rom=join(root,'fixture/pvrline.elf'),entry=join(root,'fixture.mol'),tape=join(root,'controller tape.json')
const input={schema:'keel-controller-tape@1',target:'dreamcast',rom:'sha256:'+hash(rom),tickDomain:'emulator-render-presentation',frames:121,inputs:[{frame:20,buttons:4}]}
writeFileSync(tape,JSON.stringify(input))
const base={schema:'molten-capture-request@1',entry,target:'dreamcast',exact:false,rom,expectedRom:input.rom,expectedSource:'sha256:'+hash(entry),tester:join(root,'bin/flycast_setup'),scratch,at:[0,60,120]}
function run(req,ok,name) {
 const q=join(root,`${name}.request.json`),s=join(root,`${name}.summary.json`);writeFileSync(q,JSON.stringify(req))
 const p=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000}),r=JSON.parse(readFileSync(s))
 assert.equal(p.status===0,ok,`${name}: ${p.stderr} ${JSON.stringify(r)}`);assert.equal(r.ok,ok);assert.deepEqual(readdirSync(scratch),[]);return r
}
const a=run({...base,tape,output:join(root,'output on')},true,'on')
const b=run({...base,tape,output:join(root,'output repeat')},true,'repeat')
const c=run({...base,output:join(root,'output neutral')},true,'neutral')
assert.equal(a.tickDomain,'emulator-render-presentation');assert.equal(a.tapeTickDomain,a.tickDomain)
assert.equal(a.renderer,'flycast-opengl-egl-pbuffer');assert.equal(a.boot,'flycast-hle-reios')
assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
assert(a.frames.every(f=>f.width===640 && f.height===480))
assert.notEqual(hash(a.frames[2].path),hash(c.frames[2].path),'A must affect the real game picture')
const badAxis=join(root,'bad axis.json');writeFileSync(badAxis,JSON.stringify({...input,inputs:[{frame:0,buttons:0,axis:1}]}))
const badRom=join(root,'bad rom.json');writeFileSync(badRom,JSON.stringify({...input,rom:'sha256:'+'0'.repeat(64)}))
for(const [tag,patch,reason] of [['axis',{tape:badAxis},'tape input'],['tape-rom',{tape:badRom},'identity'],['exact',{exact:true},'exact'],['order',{at:[2,1]},'sorted'],['old',{tester:'/bin/true'},'capture extension'],['rom',{expectedRom:'0'.repeat(64)},'ROM identity'],['source',{expectedSource:'0'.repeat(64)},'source identity'],['count',{at:Array.from({length:65},(_,i)=>i)},'64 frames or fields'],['size',{width:1,at:[0]},'requested size']])
 assert.match(run({...base,...patch,output:join(root,`bad ${tag}`)},false,`bad-${tag}`).errors[0],new RegExp(reason))
console.log('Flycast real PVR, repeat, controller effect, nine refusals and cleanup pass',a.frames.map(f=>hash(f.path)),hash(c.frames[2].path))
