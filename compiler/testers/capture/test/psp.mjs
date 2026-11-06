// Real PPSSPP software-frame and controller-input regression in an owned stage.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const root=resolve(process.argv[2]), runner=resolve(process.argv[3]), source='/root/work/tools/fg/ppsspp'
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const scratch=join(root,'scratch'), rom=join(source,'pspautotests/demos/pspctrl.PBP'), tape=join(root,'real psp input.json')
mkdirSync(scratch,{recursive:true})
const inputs={schema:'keel-controller-tape@1',target:'psp',rom:'sha256:'+hash(rom),tickDomain:'emulator-display-flip',frames:121,inputs:[{frame:20,buttons:0x4000}]}
writeFileSync(tape,JSON.stringify(inputs))
const base={schema:'molten-capture-request@1',entry:join(root,'fixture.mol'),target:'psp',exact:false,rom,tester:join(root,'bin/ppsspp_capture4'),assets:join(source,'assets'),scratch,at:[0,60,120],width:480,height:272,tape}
function run(req,ok,name) {
  const q=join(root,`${name}.request.json`),s=join(root,`${name}.summary.json`)
  writeFileSync(q,JSON.stringify(req));const r=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000})
  const result=JSON.parse(readFileSync(s));assert.equal(r.status===0,ok,`${name}: ${r.stderr} ${JSON.stringify(result)}`);assert.equal(result.ok,ok)
  assert.deepEqual(readdirSync(scratch),[]);return result
}
const a=run({...base,output:join(root,'psp proof')},true,'psp-proof')
const b=run({...base,output:join(root,'psp proof repeat')},true,'psp-proof-repeat')
assert.equal(a.tickDomain,'emulator-display-flip');assert.equal(a.renderer,'ppsspp-software');assert.equal(a.tapeTickDomain,a.tickDomain)
assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
const neutralTape=join(root,'neutral psp input.json')
writeFileSync(neutralTape,JSON.stringify({...inputs,inputs:[]}))
const c=run({...base,tape:neutralTape,output:join(root,'psp neutral proof')},true,'psp-neutral-proof')
assert.notEqual(hash(a.frames[2].path),hash(c.frames[2].path),'the real PSP input must change pixels')
for (const [key,patch,word] of [
  ['exact',{exact:true},'exact'],['size',{width:640},'native resolution'],['asset',{assets:'/missing'},'assets'],
  ['old',{tester:'/bin/true'},'capture extension'],['target',{target:'other'},'unsupported'],
  ['order',{at:[2,1]},'sorted'],['axis',{tape:join(root,'bad-axis.json')},'tape input'],
  ['identity',{tape:join(root,'bad-identity.json')},'identity']]) {
  if(key==='axis')writeFileSync(patch.tape,JSON.stringify({...inputs,inputs:[{frame:0,buttons:0,axis:1}]}))
  if(key==='identity')writeFileSync(patch.tape,JSON.stringify({...inputs,rom:'sha256:'+'0'.repeat(64)}))
  const result=run({...base,...patch,output:join(root,`psp bad ${key}`)},false,`psp-bad-${key}`);assert.match(result.errors[0],new RegExp(word))
}
console.log('PSP real ROM, software frames, repeated tape, input effect and eight refusal cases pass',a.frames.map(f=>hash(f.path)),hash(c.frames[2].path))
