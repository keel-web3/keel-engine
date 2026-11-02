// The storage gate. One replay of a game in ranges and steps, on C++, TS and each machine asked for, gives one digest:
// a machine's checkpoint goes back through the native snapshot's own shape and the native digest's own sums.
// Usage: node range_game.mjs --bin MOLTEN [--on host,gbc,md,n64,...]
import { execFileSync, spawnSync } from 'node:child_process'
import { cpSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const flag = (name, fallback) => {
  const i = process.argv.indexOf(name)
  return i < 0 ? fallback : process.argv[i + 1]
}
const bin = resolve(flag('--bin', join(here, '../../build/molten')))
const on = flag('--on', 'host').split(',')
const scratch = join(here, '../../build/range-game')
rmSync(scratch, { recursive: true, force: true })
mkdirSync(scratch, { recursive: true })
for (const f of ['range_game.mol']) cpSync(join(here, f), join(scratch, f))
writeFileSync(join(scratch, 'stubs.mol'), 'module stubs\n\nstub const input.pad: u8\n')
let failed = 0
const fail = (what) => {
  failed += 1
  console.log(`FAIL  ${what}`)
}

const replayFor = (target, frames) => {
  const inputs = []
  for (let f = 3; f < frames; f += 7) inputs.push({ frame: f, set: 'input.pad', value: (f * 5) & 3 })
  const file = join(scratch, `${target}.replay.json`)
  writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry: 'range_game.mol', target, seed: 7, frames, inputs }))
  return file
}

class Digest {
  h = 0xcbf29ce484222325n
  byte(b) { this.h = BigInt.asUintN(64, (this.h ^ BigInt(b)) * 0x100000001b3n) }
  word(w) { const v = BigInt.asUintN(64, BigInt(w)); for (let i = 0n; i < 64n; i += 8n) this.byte((v >> i) & 255n) }
  text(s) { this.word(s.length); for (const c of Buffer.from(s)) this.byte(c) }
  hex() { return this.h.toString(16).padStart(16, '0') }
}

const snapshot = (replay, frame) => JSON.parse(execFileSync(bin, ['snapshot', '--replay', replay, '--frame', String(frame), '--json'], { encoding: 'utf8', maxBuffer: 1 << 28, cwd: scratch }))

// The native digest's sums, in JS, over a snapshot. The first check is that it gives what the C++ gave.
function digestOf(snap) {
  const d = new Digest()
  d.word(snap.tick)
  for (const t of snap.tables) {
    d.text(t.name)
    d.word(t.count)
    for (const [name, column] of Object.entries(t.columns)) {
      d.text(name)
      d.word(column.length)
      for (const v of column) d.word(typeof v === 'boolean' ? (v ? 1 : 0) : BigInt(typeof v === 'string' ? v : Math.round(v)))
    }
  }
  return d.hex()
}

// A checkpoint's rows out of a save, by the machine's own layout.
function checkpoints(dir, sav) {
  const cut = JSON.parse(readFileSync(join(dir, 'cut.json'), 'utf8'))
  const data = readFileSync(sav)
  if (data.toString('latin1', 0, 4) !== 'MOLT') throw new Error('the ROM never finished its replay')
  const bytes = data.readUInt16LE(6), count = data.readUInt16LE(8)
  const read = (at, c) => {
    const signed = c.type.startsWith('i')
    if (c.size === 1) return signed ? data.readInt8(at) : data[at]
    if (c.size === 2) return signed ? data.readInt16LE(at) : data.readUInt16LE(at)
    return signed ? data.readInt32LE(at) : data.readUInt32LE(at)
  }
  const out = []
  for (let n = 0; n < count; n += 1) {
    let at = 32 + n * bytes
    const tick = data.readUInt32LE(at)
    at += 4
    const tables = {}
    for (const t of cut.tables) {
      let rows = 1
      if (!t.state) { rows = data[at]; at += 1 }
      const width = t.columns.reduce((a, x) => a + x.size, 0)
      const held = {}
      for (const c of t.columns) held[c.name] = []
      for (let r = 0; r < rows; r += 1) {
        let f = at + r * width
        for (const c of t.columns) { held[c.name].push(read(f, c)); f += c.size }
      }
      at += width * t.keep
      tables[t.name] = held
    }
    out.push({ frame: (n + 1) * cut.stride, tick, tables })
  }
  return out
}

function machineDigest(name, dir, sav, replay) {
  const digests = []
  const told = new Set()
  for (const c of checkpoints(dir, sav)) {
    const snap = snapshot(replay, c.frame)
    const wanted = digestOf(snap)
    snap.tick = c.tick
    for (const t of snap.tables) {
      const held = c.tables[t.name]
      if (held === undefined) continue
      for (const k of Object.keys(t.columns)) {
        if (held[k] === undefined) continue
        if (String(held[k]) !== String(t.columns[k]) && !told.has(k)) {
          told.add(k)
          console.log(`  ${name} first differs at frame ${c.frame}: ${t.name}.${k} ${held[k]}, native ${t.columns[k]}`)
        }
        t.columns[k] = held[k]
      }
    }
    const got = digestOf(snap)
    if (got !== wanted) fail(`${name} frame ${c.frame}: ${got}, native ${wanted}`)
    digests.push(got)
  }
  console.log(`${name}: ${digests.length} checkpoints, last ${digests[digests.length - 1]}`)
  return digests
}

const frames = 240
const play = replayFor('gbc', frames)
const native = JSON.parse(execFileSync(bin, ['replay', play, '--json'], { encoding: 'utf8', cwd: scratch, maxBuffer: 1 << 28 }).trim().split('\n').pop())
const onTs = JSON.parse(execFileSync(bin, ['replay', play, '--engine', 'ts', '--json'], { encoding: 'utf8', cwd: scratch, maxBuffer: 1 << 28 }).trim().split('\n').pop())
console.log(`cpp: ${native.digest}\nts: ${onTs.digest}`)
if (native.digest !== onTs.digest) fail('C++ and TS differ')
const mine = digestOf(snapshot(play, frames))
if (mine !== native.digest) fail(`this digest sums to ${mine}, and C++ gave ${native.digest}`)

function host(name, env, folder) {
  const out = join(scratch, folder)
  const built = spawnSync(bin, ['build', '--target', 'gbc', join(scratch, 'range_game.mol'), '-o', out, '--replay', play, '--c-only', '--json'], { encoding: 'utf8', cwd: scratch, env: { ...process.env, ...env } })
  if (built.status !== 0) return fail(`${name}: ${built.stdout.slice(0, 500)}`)
  for (const f of ['rt.h', 'main.c']) writeFileSync(join(out, f), readFileSync(join(here, '../gbc_host', f)))
  const cc = spawnSync('clang', ['-std=c11', '-w', '-fpack-struct=1', 'main.c', '-o', 'run'], { cwd: out, encoding: 'utf8' })
  if (cc.status !== 0) return fail(`${name}: ${cc.stderr.slice(0, 500)}`)
  spawnSync(join(out, 'run'), [join(out, 'host.sav')])
  return { digests: machineDigest(name, out, join(out, 'host.sav'), play), columns: JSON.parse(readFileSync(join(out, 'cut.json'), 'utf8')).tables.flatMap((t) => t.columns.map((c) => c.size)) }
}

if (on.includes('host')) {
  const narrow = host('host, narrow tables', {}, 'narrow')
  // The same game with every table column at 32 bits: more bytes, and no value moves.
  const targets = join(scratch, 'targets')
  cpSync(join(here, '../../../recipes/targets'), targets, { recursive: true })
  const profile = JSON.parse(readFileSync(join(targets, 'gbc.json'), 'utf8'))
  writeFileSync(join(targets, 'gbc.json'), JSON.stringify({ ...profile, tableBits: 32 }))
  const wide = host('host, 32-bit tables', { KEEL_TARGETS_DIR: targets }, 'wide')
  if (narrow && wide) {
    if (String(narrow.digests) !== String(wide.digests)) fail('narrow storage changed a digest')
    if (String(narrow.columns) === String(wide.columns)) fail('the wide build held nothing wider')
    console.log(`columns ${narrow.columns.join(' ')} and ${wide.columns.join(' ')} give one digest`)
  }
}

for (const target of on.filter((t) => t !== 'host')) {
  const out = join(scratch, target)
  const early = ['n64', 'ps1', 'ds'].includes(target)
  const replay = replayFor(early ? 'n64' : 'gbc', 240)
  const built = spawnSync(bin, ['build', '--target', target, join(scratch, 'range_game.mol'), '-o', out, '--replay', replay, '--json'], { encoding: 'utf8', cwd: scratch, maxBuffer: 1 << 26 })
  if (built.status !== 0) {
    fail(`${target}: ${built.stdout.slice(0, 600)}`)
    continue
  }
  const row = JSON.parse(execFileSync(bin, ['targets', '--json'], { encoding: 'utf8' })).targets.find((t) => t.id === target)
  const rom = JSON.parse(built.stdout).rom
  const played = spawnSync('sh', [join(here, '../../testers', row.tester, 'play.sh'), rom, out, 'game', '240'], { encoding: 'utf8', maxBuffer: 1 << 26 })
  if (played.status !== 0) {
    fail(`${target}: ${played.stdout.slice(0, 300)}${played.stderr.slice(0, 300)}`)
    continue
  }
  try { machineDigest(target, out, join(out, 'game.sav'), replay) } catch (e) { fail(`${target}: ${e.message}`) }
}
console.log(failed === 0 ? 'one digest' : `${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
