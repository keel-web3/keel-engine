// Record a real SameBoy live session using its editor protocol.
import { spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const root = resolve(process.argv[2]), rom = join(root,'roms/fixture.gb'), frames = join(root,'live.frames'), tape = join(root,'live.tape.json')
const hash = createHash('sha256').update(readFileSync(rom)).digest('hex')
writeFileSync(join(root,'fixture.mol'),'// test identity\n'); writeFileSync(frames,Buffer.alloc(64))
const child = spawn(join(root,'bin/sameboy_live'), ['--frames',frames,'--target','gb','--sha256',hash,'--entry',join(root,'fixture.mol'),rom], {stdio:['pipe','pipe','pipe']})
let output = '', error = ''; child.stdout.on('data',x=>output+=x); child.stderr.on('data',x=>error+=x)
const sleep = ms => new Promise(r=>setTimeout(r,ms))
async function until(test) { for (let i=0;i<400;i++) { if (test()) return; await sleep(50) } throw Error(`timeout: ${output} ${error}`) }
function tick() { const b=readFileSync(frames); return b.length>=64 ? b.readUInt32LE(12) : 0 }
try {
  await until(()=>tick()>10); child.stdin.write('k 1 Z\n'); await until(()=>tick()>40); child.stdin.write('k 0 Z\n')
  await until(()=>tick()>320); child.stdin.write('p 1\n'); await sleep(200); child.stdin.write(`w ${tape}\n`)
  await until(()=>output.includes('Saved the tape')); child.stdin.end()
  const status = await new Promise(r=>child.on('exit',r)); assertTape(status)
} finally { if (child.exitCode === null) child.kill('SIGTERM') }
function assertTape(status) {
  if (status !== 0) throw Error(`live exited ${status}: ${error}`)
  const t=JSON.parse(readFileSync(tape)); if (t.rom !== `sha256:${hash}` || !t.inputs.some(x=>x.value & 16)) throw Error('recorded input or identity missing')
  console.log(`recorded ${t.frames} game-input ticks, ${t.inputs.length} changes: ${tape}`)
}
