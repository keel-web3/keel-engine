// Integration checks against the owned PC stage and its real emulator cores.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const root = resolve(process.argv[2]), runner = resolve(process.argv[3]), scratch = join(root,'scratch'), entry = join(root,'fixture.mol')
const hash = path => createHash('sha256').update(readFileSync(path)).digest('hex')
const invoke = (req, ok, tag) => {
  const q = join(root,`check-${tag}.json`), s = join(root,`check-${tag}-summary.json`); writeFileSync(q,JSON.stringify(req))
  const p = spawnSync(process.execPath,[runner,q,s],{encoding:'utf8',timeout:130000}), result=JSON.parse(readFileSync(s))
  assert.equal(p.status === 0, ok, `${tag}: ${p.stderr} ${JSON.stringify(result)}`); assert.equal(result.ok,ok)
  assert.deepEqual(readdirSync(scratch),[]); return result
}
const cases = [
  ['gba',join(root,'roms/input.gba'),join(root,'bin/mgba_capture'),1],
  ['md',join(root,'md-rom/game.md'),join(root,'bin/ares16_v2'),16],
  ['snes','/root/work/tools/t16/pvsneslib/pvsneslib/snes-examples/bin/controller.sfc',join(root,'bin/ares16_v2'),16],
  ['n64','/root/libdragon/examples/controllertest/controllertest.z64',join(root,'bin/n64_v2'),16],
  ['ds',join(root,'ds-fixture/fixture.nds'),join(root,'bin/ds_v2'),1],
]
mkdirSync(scratch,{recursive:true})
for (const [target,rom,tester,buttons] of cases) {
  const base={schema:'molten-capture-request@1',entry,target,exact:false,rom,tester,scratch,at:[0,60,180]}
  const tape=join(root,`check-${target}.tape.json`), json={schema:'keel-controller-tape@1',target,rom:'sha256:'+hash(rom),tickDomain:'emulator-video-frame',frames:181,inputs:[{frame:0,buttons}]}
  writeFileSync(tape,JSON.stringify(json)); const a=invoke({...base,tape,output:join(root,`check-${target}-on`)},true,target+'-on')
  const repeat=invoke({...base,tape,output:join(root,`check-${target}-repeat`)},true,target+'-repeat')
  assert.deepEqual(a.frames.map(f=>hash(f.path)),repeat.frames.map(f=>hash(f.path)))
  json.inputs=[];writeFileSync(tape,JSON.stringify(json));const b=invoke({...base,tape,output:join(root,`check-${target}-zero`)},true,target+'-zero')
  assert.notEqual(hash(a.frames[2].path),hash(b.frames[2].path),`${target} actual button must affect pixels`)
  assert.equal(a.tapeTickDomain,'emulator-video-frame')
  if (target === 'n64') assert.equal(a.sizeVaries,true)
  assert.match(invoke({...base,exact:true,output:join(root,`check-${target}-exact`)},false,target+'-exact').errors[0],/exact mode/)
  json.inputs=[{frame:0,buttons,axis:1}];writeFileSync(tape,JSON.stringify(json));assert.match(invoke({...base,tape,output:join(root,`check-${target}-axis`)},false,target+'-axis').errors[0],/tape input/)
  json.inputs=[];json.rom='sha256:'+'0'.repeat(64);writeFileSync(tape,JSON.stringify(json));assert.match(invoke({...base,tape,output:join(root,`check-${target}-bad`)},false,target+'-bad').errors[0],/identity/)
  console.log(target, a.frames.map(x=>`${x.width}x${x.height}`).join(','),hash(a.frames[2].path),hash(b.frames[2].path))
}
// A source script is not a controller tape. The builder receipt binds the input, ROM and entry.
{
  const rom=join(root,'roms/input.gba'),input=join(root,'script.json'),receipt=join(root,'script-receipt.json')
  writeFileSync(input,JSON.stringify({schema:'molten-replay@1',inputs:[]}))
  const proof={schema:'molten-embedded-input@1',target:'gba',rom:'sha256:'+hash(rom),input:'sha256:'+hash(input),entry:'sha256:'+hash(entry)}
  writeFileSync(receipt,JSON.stringify(proof))
  const req={schema:'molten-capture-request@1',entry,target:'gba',exact:false,rom,tester:join(root,'bin/mgba_capture'),scratch,at:[0],input,inputReceipt:receipt,output:join(root,'check-script')}
  assert.equal(invoke(req,true,'script').inputIdentity,'caller-supplied-builder-receipt')
  writeFileSync(input,JSON.stringify({schema:'molten-replay@1',inputs:[1]}))
  assert.match(invoke({...req,output:join(root,'check-script-bad')},false,'script-bad').errors[0],/receipt identity/)
}
// A genuine existing live tape may move if ROM and the current entry bytes match the caller's hash.
{
  const rom=join(root,'recorded/roms/fixture.gb'), old=join(root,'recorded/live.tape.json'), moved=join(root,'moved-entry.mol')
  writeFileSync(moved,readFileSync(join(root,'recorded/fixture.mol')))
  const req={schema:'molten-capture-request@1',entry:moved,expectedSource:'sha256:'+hash(moved),target:'gb',exact:false,rom,tester:join(root,'bin/sameboy_capture'),boot:join(root,'sameboy/build/bin/tester/dmg_boot.bin'),scratch,at:[0,180],tape:old,output:join(root,'check-relocated')}
  assert.equal(invoke(req,true,'relocated').inputIdentity,'rom-sha256-and-current-entry-sha256')
  assert.match(invoke({...req,expectedSource:'0'.repeat(64),output:join(root,'check-relocated-bad')},false,'relocated-bad').errors[0],/source identity/)
}
console.log('controller input, source receipt, relocation and refusal checks pass')
// PCSX-Redux uses its software GPU's VSync and framebuffer API in an owned config directory.
{
  const req={schema:'molten-capture-request@1',entry,target:'ps1',exact:false,rom:join(root,'psx-fixture/hello.exe'),tester:join(root,'source/compiler/testers/capture/pcsx_capture.sh'),emulator:'/root/work/tools/pcsx-redux/pcsx-redux',boot:'/root/work/tools/pcsx-redux/src/mips/openbios/openbios.bin',scratch,at:[0,60,120],output:join(root,'check-ps1')}
  const a=invoke(req,true,'ps1'), b=invoke({...req,output:join(root,'check-ps1-repeat')},true,'ps1-repeat')
  assert.deepEqual(a.frames.map(f=>hash(f.path)),b.frames.map(f=>hash(f.path)))
  assert.equal(a.sizeVaries,true); assert.equal(a.frames[2].width,320); assert.equal(a.frames[2].height,240)
  assert.match(invoke({...req,tape:'/nope',output:join(root,'check-ps1-tape')},false,'ps1-tape').errors[0],/tape is not supported/)
  console.log('ps1',a.frames.map(f=>`${f.width}x${f.height}`).join(','),hash(a.frames[2].path))
}
