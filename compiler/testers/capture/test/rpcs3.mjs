// Actual Molten PS3 ROM through the real RSX renderer, without a window.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { inflateSync } from 'node:zlib'
const [root, runner, entry, gx2, tester] = process.argv.slice(2).map(x => resolve(x))
const sample = process.argv[7] && resolve(process.argv[7])
const scratch = join(root, 'scratch')
mkdirSync(scratch, { recursive: true })
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
function nonblank(path) {
  const png = readFileSync(path); let pos = 8; const chunks = []
  while (pos < png.length) { const n = png.readUInt32BE(pos), type = png.toString('ascii', pos+4, pos+8); if (type === 'IDAT') chunks.push(png.subarray(pos+8,pos+8+n)); pos += n+12 }
  const data = inflateSync(Buffer.concat(chunks)), width = png.readUInt32BE(16), height = png.readUInt32BE(20); let first
  for (let y=0; y<height; y++) for (let x=0; x<width; x++) { const rgb = data.readUIntBE(y*(width*4+1)+1+x*4, 3); if (first === undefined) first = rgb; else if (rgb !== first) return true }
  return false
}
const base = { schema: 'molten-capture-request@1', entry, target: 'ps3', exact: false, rom: gx2,
  expectedSource: 'sha256:'+hash(entry), expectedRom: 'sha256:'+hash(gx2), tester, scratch, at: [0,30,60] }
function run(name, patch, ok = true) {
  const q = join(root, name+'.request.json'), s = join(root, name+'.summary.json')
  writeFileSync(q, JSON.stringify({ ...base, ...patch, output: join(root, name) }))
  const p = spawnSync(process.execPath, [runner,q,s], { encoding:'utf8', timeout:150000, env:{...process.env,TMPDIR:scratch} })
  const result = JSON.parse(readFileSync(s)); assert.equal(p.status === 0, ok, `${name}: ${p.stderr} ${JSON.stringify(result.errors)}`)
  assert.equal(result.ok, ok); assert.deepEqual(readdirSync(scratch), [])
  return result
}
const a = run('gx2-a', {}), b = run('gx2-b', {})
assert.equal(a.renderer, 'rpcs3-opengl-egl-rsx-texture'); assert.equal(a.tickDomain, 'rpcs3-rsx-presentation')
assert(a.frames.every(f => f.width === 1280 && f.height === 720))
assert(nonblank(a.frames[2].path), 'real PS3 frame is blank')
assert.deepEqual(a.frames.map(f => hash(f.path)), b.frames.map(f => hash(f.path)), 'same-PC PS3 repeat differs')
if (sample) {
  const realSample = run('upstream-cube', {rom:sample, expectedRom:'sha256:'+hash(sample)})
  assert(realSample.frames.every(f => f.width === 1280 && f.height === 720))
  assert(nonblank(realSample.frames[2].path), 'upstream RSX sample is blank')
}
for (const [name,patch,reason] of [
  ['exact',{exact:true},/exact/], ['rom',{expectedRom:'0'.repeat(64)},/ROM identity/],
  ['source',{expectedSource:'0'.repeat(64)},/source identity/], ['input',{input:'/tmp/input'},/unsupported RPCS3 request field/],
  ['tape',{tape:'/tmp/tape'},/unsupported RPCS3 request field/], ['extra',{bogus:1},/unsupported RPCS3 request field/],
  ['size-auto',{sizeAuto:'yes'},/sizeAuto must be boolean/],
  ['order',{at:[2,1]},/sorted/], ['count',{at:Array.from({length:65},(_,i)=>i)},/64 frames/],
  ['old',{tester:'/bin/true'},/capture extension/], ['size',{width:1},/requested size/]
]) assert.match(run('bad-'+name,patch,false).errors[0],reason)
const savedFlash = process.env.KEEL_CAPTURE_RPCS3_FLASH
process.env.KEEL_CAPTURE_RPCS3_FLASH = join(root, 'missing-flash')
const missingFlash = run('bad-flash', { at:[0] }, false)
assert.match(missingFlash.errors[0], /owner-local dev_flash marker is unavailable/)
if (savedFlash === undefined) delete process.env.KEEL_CAPTURE_RPCS3_FLASH
else process.env.KEEL_CAPTURE_RPCS3_FLASH = savedFlash
// A hostile owned tester ignores TERM. The runner must escalate and remove only its scratch.
const fake = join(root,'fake-tester.mjs'), pidFile = join(root,'fake.pid'), q = join(root,'term.request.json'), s = join(root,'term.summary.json')
writeFileSync(fake, `#!/usr/bin/env node\nimport {writeFileSync} from 'node:fs'; if(process.argv[2]==='--keel-capture-version'){console.log('keel-rpcs3-capture@1');process.exit(0)} process.on('SIGTERM',()=>{});writeFileSync(${JSON.stringify(pidFile)},String(process.pid));setInterval(()=>{},1000);\n`, {mode:0o755})
mkdirSync(fake+'.resources/Icons/ui', {recursive:true}); writeFileSync(fake+'.resources/Icons/ui/fade_top.png','fixture')
writeFileSync(q,JSON.stringify({...base,tester:fake,at:[0],output:join(root,'term')}))
const child = spawn(process.execPath,[runner,q,s],{stdio:'ignore'})
let ready = false
for (let i=0; i<100; i++) { if (existsSync(pidFile)) { ready=true; break } await new Promise(r=>setTimeout(r,50)) }
assert(ready,'fake tester did not start'); child.kill('SIGTERM')
const status = await Promise.race([new Promise(resolve=>child.once('close',resolve)),new Promise((_,reject)=>{ const timer=setTimeout(()=>reject(Error('runner did not exit')),10000); timer.unref() })])
assert.notEqual(status,0); assert.match(JSON.parse(readFileSync(s)).errors[0],/SIGTERM/)
assert.throws(()=>process.kill(Number(readFileSync(pidFile,'utf8')),0),{code:'ESRCH'})
assert.deepEqual(readdirSync(scratch),[])
console.log('RPCS3 real repeat, refusals and TERM to KILL cleanup pass',a.frames.map(f=>hash(f.path)))
