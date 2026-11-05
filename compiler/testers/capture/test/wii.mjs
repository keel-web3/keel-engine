// Installed devkitPro Wii GX homebrew, through Dolphin's no-window software path.
import assert from 'node:assert/strict'
import {createHash} from 'node:crypto'
import {spawnSync} from 'node:child_process'
import {mkdirSync,readFileSync,readdirSync,writeFileSync} from 'node:fs'
import {join,resolve} from 'node:path'
const root=resolve(process.argv[2]), runner=resolve(process.argv[3]), scratch=join(root,'e3-wii-scratch')
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const rom=join(root,'e3-wii-fixture/e3-wii-fixture.elf');mkdirSync(scratch,{recursive:true})
const base={schema:'molten-capture-request@1',entry:join(root,'fixture.mol'),target:'wii',exact:false,rom,expectedRom:'sha256:'+hash(rom),tester:join(root,'bin/dolphin_v2'),scratch,at:[0,60,120]}
function run(req,ok,name) {
 const q=join(root,`e3-wii-${name}.json`),s=join(root,`e3-wii-${name}-summary.json`);writeFileSync(q,JSON.stringify(req))
 const p=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000}),r=JSON.parse(readFileSync(s))
 assert.equal(p.status===0,ok,`${name}: ${p.stderr} ${JSON.stringify(r)}`);assert.equal(r.ok,ok);assert.deepEqual(readdirSync(scratch),[]);return r
}
const a=run({...base,output:join(root,'e3-wii-on')},true,'on')
const b=run({...base,output:join(root,'e3-wii-repeat')},true,'repeat')
assert.equal(a.boot,'dolphin-hle-ios');assert.equal(a.tickDomain,'emulator-video-field')
assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
const inputRom=join(root,'e3-wii-input-fixture/e3-wii-input-fixture.elf')
const tape=join(root,'e3-wii-test-tape.json')
writeFileSync(tape,JSON.stringify({schema:'keel-controller-tape@1',target:'wii',rom:'sha256:'+hash(inputRom),tickDomain:'emulator-video-field',frames:121,inputs:[{frame:20,buttons:0x100}]}))
const inputBase={...base,rom:inputRom,expectedRom:'sha256:'+hash(inputRom)}
const pressed=run({...inputBase,tape,output:join(root,'e3-wii-test-input-on')},true,'input-on')
const repeated=run({...inputBase,tape,output:join(root,'e3-wii-test-input-repeat')},true,'input-repeat')
const neutral=run({...inputBase,output:join(root,'e3-wii-test-input-off')},true,'input-off')
assert.equal(pressed.tapeTickDomain,'emulator-video-field')
assert.deepEqual(pressed.frames.map(f=>hash(f.path)),repeated.frames.map(f=>hash(f.path)))
assert.notEqual(hash(pressed.frames[2].path),hash(neutral.frames[2].path),'GC A must change Wii game picture')
for(const [tag,patch,reason] of [['exact',{exact:true},'exact'],['order',{at:[2,1]},'sorted'],['old',{tester:'/bin/true'},'capture extension'],['rom',{expectedRom:'0'.repeat(64)},'ROM identity'],['model',{target:'gamecube'},'target does not match'],['count',{at:Array.from({length:65},(_,i)=>i)},'64 frames or fields']])
 assert.match(run({...base,...patch,output:join(root,`e3-wii-bad-${tag}`)},false,`bad-${tag}`).errors[0],new RegExp(reason))
console.log('Wii real software XFB, repeat, input effect, model mismatch, refusals and cleanup pass',a.frames.map(f=>hash(f.path)))
