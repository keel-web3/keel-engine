// Real 3DS homebrew, two native software screens, without a window.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const root=resolve(process.argv[2]), runner=resolve(process.argv[3]), scratch=join(root,'azahar-scratch')
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
mkdirSync(scratch,{recursive:true})
const rom=join(root,'azahar-probe/fixture/fixture.3dsx')
const base={schema:'molten-capture-request@1',entry:join(root,'fixture.mol'),target:'3ds',exact:false,rom,expectedRom:'sha256:'+hash(rom),tester:join(root,'bin/azahar_capture2'),scratch,at:[0,60,120]}
function run(req,ok,name) {
 const q=join(root,`azahar-${name}.request.json`), s=join(root,`azahar-${name}.summary.json`)
 writeFileSync(q,JSON.stringify(req));const p=spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000})
 const result=JSON.parse(readFileSync(s));assert.equal(p.status===0,ok,`${name}: ${p.stderr} ${JSON.stringify(result)}`);assert.equal(result.ok,ok)
 assert.deepEqual(readdirSync(scratch),[]);return result
}
const a=run({...base,output:join(root,'azahar output')},true,'on')
const b=run({...base,output:join(root,'azahar repeat')},true,'repeat')
assert.equal(a.renderer,'azahar-software-screens');assert.equal(a.tickDomain,'emulator-video-frame')
assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
assert(a.frames.every(f=>f.width===400 && f.height===480))
for (const [tag,patch,word] of [['exact',{exact:true},'exact'],['rom',{expectedRom:'0'.repeat(64)},'ROM identity'],['tape',{tape:join(root,'none')},'tape'],['old',{tester:'/bin/true'},'capture extension'],['size',{width:320},'native resolution'],['order',{at:[2,1]},'sorted'],['count',{at:Array.from({length:65},(_,i)=>i)},'64 frames or fields']]) {
 const result=run({...base,...patch,output:join(root,'azahar bad '+tag)},false,'bad-'+tag);assert.match(result.errors[0],new RegExp(word))
}
console.log('Azahar real 3DS, repeated native software screens, seven refusals and scratch cleanup pass',a.frames.map(f=>hash(f.path)))
