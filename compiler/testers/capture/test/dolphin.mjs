// PC integration: actual devkitPro GX triangle through Dolphin's no-window software renderer.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const root=resolve(process.argv[2]), runner=resolve(process.argv[3]), scratch=join(root,'dolphin-scratch')
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
mkdirSync(scratch,{recursive:true})
const rom=join(root,'dolphin-pad-fixture/dolphin-pad-fixture.elf')
const base={schema:'molten-capture-request@1',entry:join(root,'fixture.mol'),target:'gamecube',exact:false,rom,expectedRom:'sha256:'+hash(rom),tester:join(root,'bin/dolphin_setup3'),scratch,at:[0,60,120]}
function run(req,ok,name) {
  const q=join(root,`dolphin-${name}.request.json`), s=join(root,`dolphin-${name}.summary.json`)
  writeFileSync(q,JSON.stringify(req));const p=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000})
  const result=JSON.parse(readFileSync(s));assert.equal(p.status===0,ok,`${name}: ${p.stderr} ${JSON.stringify(result)}`);assert.equal(result.ok,ok)
  assert.deepEqual(readdirSync(scratch),[]);return result
}
const tape=join(root,'dolphin-input.json')
writeFileSync(tape,JSON.stringify({schema:'keel-controller-tape@1',target:'gamecube',rom:'sha256:'+hash(rom),tickDomain:'emulator-video-field',frames:121,inputs:[{frame:20,buttons:0x100}]}))
const a=run({...base,tape,output:join(root,'dolphin output')},true,'on')
const b=run({...base,tape,output:join(root,'dolphin repeat')},true,'repeat')
writeFileSync(join(root,'dolphin-bad-rom-tape.json'),JSON.stringify({schema:'keel-controller-tape@1',target:'gamecube',rom:'sha256:'+'0'.repeat(64),tickDomain:'emulator-video-field',frames:121,inputs:[]}))
writeFileSync(join(root,'dolphin-bad-axis-tape.json'),JSON.stringify({schema:'keel-controller-tape@1',target:'gamecube',rom:'sha256:'+hash(rom),tickDomain:'emulator-video-field',frames:121,inputs:[{frame:0,buttons:0,axis:1}]}))
const neutral=run({...base,output:join(root,'dolphin neutral')},true,'neutral')
assert.notEqual(hash(a.frames[2].path),hash(neutral.frames[2].path),'real A button changes GX picture')
assert.equal(a.tickDomain,'emulator-video-field');assert.equal(a.renderer,'dolphin-software-xfb')
assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
assert(a.frames.every(f=>f.width===640 && f.height===480))
for (const [tag,patch,word] of [['exact',{exact:true},'exact'],['rom',{expectedRom:'0'.repeat(64)},'ROM identity'],['identity',{tape:join(root,'dolphin-bad-rom-tape.json')},'identity'],['axis',{tape:join(root,'dolphin-bad-axis-tape.json')},'tape input'],['old',{tester:'/bin/true'},'capture extension'],['order',{at:[2,1]},'sorted'],['count',{at:Array.from({length:65},(_,i)=>i)},'64 frames or fields']]) {
 const result=run({...base,...patch,output:join(root,'dolphin bad '+tag)},false,'bad-'+tag);assert.match(result.errors[0],new RegExp(word))
}
console.log('Dolphin real GX, repeated software XFB fields, pad effect, seven refusals and scratch cleanup pass',a.frames.map(f=>hash(f.path)))
