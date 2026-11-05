// Narrow adapter check with real generated ROMs; paths are supplied by the owned test stage.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { inflateSync } from 'node:zlib'
const root = resolve(process.argv[2]), runner = resolve(process.argv[3])
const digest = p => createHash('sha256').update(readFileSync(p)).digest('hex')
mkdirSync(join(root, 'scratch'), {recursive: true})
function colours(file) {
  const b = readFileSync(file); let at = 8, idat = []
  while (at < b.length) { const n = b.readUInt32BE(at), type = b.toString('ascii',at+4,at+8); if (type === 'IDAT') idat.push(b.subarray(at+8,at+8+n)); at += n+12 }
  const raw = inflateSync(Buffer.concat(idat)), width = b.readUInt32BE(16), height = b.readUInt32BE(20), colors = new Set()
  for (let y=0;y<height;y++) for (let x=0;x<width;x++) { const p=y*(width*4+1)+1+x*4; colors.add(raw.subarray(p,p+3).toString('hex')) }
  return colors.size
}
function run(req, good) {
  const f = join(root, 'request.json'), s = join(root, 'summary.json')
  writeFileSync(f, JSON.stringify(req))
  const p = spawnSync(process.execPath, [runner, f, s], {encoding:'utf8', timeout: 130000})
  const result = JSON.parse(readFileSync(s, 'utf8'))
  assert.equal(p.status === 0, good, `${p.stderr} ${JSON.stringify(result)}`)
  assert.equal(result.ok, good)
  assert.deepEqual(readdirSync(join(root, 'scratch')), [])
  return result
}
for (const target of ['gb', 'gbc', 'gba', 'snes']) {
  const gameboy = target === 'gb' || target === 'gbc', snes = target === 'snes'
  const rom = snes ? '/root/work/tools/t16/pvsneslib/pvsneslib/snes-examples/bin/hello_world.sfc' : join(root, 'roms', `fixture.${target}`)
  const req = {schema:'molten-capture-request@1', entry:join(root, 'fixture.mol'), target, exact:false, rom,
    tester:join(root,'bin', gameboy ? 'sameboy_capture' : snes ? 'ares16_capture' : 'mgba_capture'), boot:join(root,'sameboy/build/bin/tester',target === 'gb' ? 'dmg_boot.bin':'cgb_boot.bin'),
    scratch:join(root,'scratch'), output:join(root,`out ${target}`), at: gameboy ? [0,300,360] : [0,60,120],
    width:gameboy ? 160:snes ? 564:240, height:gameboy ? 144:snes ? 242:160, expectedRom:`sha256:${digest(rom)}`, expectedSource:`sha256:${digest(join(root,'fixture.mol'))}`}
  const first = run(req,true); assert.equal(first.frames.length,3); assert.equal(first.sourceIdentity,'entry-sha256-only')
  const hashes = first.frames.map(f => digest(f.path)); assert(hashes.every(Boolean)); assert(colours(first.frames[2].path) > 1, `${target} picture is blank`)
  const repeat = run({...req,output:join(root, `repeat ${target}`)},true)
  assert.deepEqual(repeat.frames.map(f=>digest(f.path)),hashes)
  assert.equal(first.tickDomain,'emulator-video-frame')
  for (const patch of [{exact:true},{at:[2,1]},{width:1},{expectedRom:'0'.repeat(64)},{expectedSource:'0'.repeat(64)},{camera:'x'},{input:'/nope'}]) assert(run({...req,...patch,output:join(root,`bad ${target}`)},false).errors.length)
  const wrong = run({...req,tester:'/bin/true',output:join(root,`old ${target}`)},false)
  assert.match(wrong.errors[0],/capture extension/)
  const old = run(req,false); assert.match(old.errors[0],/output already exists/)
  console.log(target, JSON.stringify(hashes))
}
// Replay a tape produced by the unmodified live tester, and compare with no input.
{
  const rom = join(root,'roms/fixture.gb'), tape = join(root,'live.tape.json')
  const req = {schema:'molten-capture-request@1', entry:join(root,'fixture.mol'), target:'gb', exact:false,
    rom, tester:join(root,'bin/sameboy_capture'), boot:join(root,'sameboy/build/bin/tester/dmg_boot.bin'),
    scratch:join(root,'scratch'), output:join(root,'tape proof'), at:[0,300,360], width:160, height:144, tape}
  const a=run(req,true), b=run({...req, output:join(root,'tape repeat')},true)
  assert.deepEqual(a.frames.map(f=>digest(f.path)),b.frames.map(f=>digest(f.path)))
  assert.equal(a.inputIdentity,'rom-sha256-and-entry-path'); assert.equal(a.tapeTickDomain,'game-input-read')
  const plain=run({...req,tape:undefined,output:join(root,'tape no input')},true)
  assert.notEqual(digest(a.frames[2].path),digest(plain.frames[2].path),'recorded input must change the actual picture')
  const bad = JSON.parse(readFileSync(tape,'utf8')); bad.rom='sha256:'+'0'.repeat(64)
  const wrong=join(root,'bad-tape.json'); writeFileSync(wrong,JSON.stringify(bad))
  assert.match(run({...req,tape:wrong,output:join(root,'tape bad')},false).errors[0],/identity mismatch/)
  bad.rom=`sha256:${digest(rom)}`; bad.inputs=[{frame:0,set:'other',value:1}]; writeFileSync(wrong,JSON.stringify(bad))
  assert.match(run({...req,tape:wrong,output:join(root,'tape bad')},false).errors[0],/tape input/)
  console.log('recorded tape repeat, visual input effect, and identity refusals pass', a.frames.map(f=>digest(f.path)))
}
