// The SameBoy tester's live mode, end to end, as the editor drives it: the GBC example plays in a frames file, takes
// keys and ticks over stdin, goes back and forth frame-exactly, and saves a tape that the gate proves with the same digest.
// Usage: node live_check.mjs [--bin MOLTEN] [--out DIR] [--png FILE]. Needs GBDK and the tester, which `molten play` installs.
// Prints `pass  name` or `FAIL  name: why` a line, and exits 1 if any failed.
import { spawn, spawnSync } from 'node:child_process'
import { closeSync, existsSync, mkdirSync, openSync, readFileSync, readSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { crc32, deflateSync } from 'node:zlib'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '../..')
const args = process.argv.slice(2)
const opt = (name, fallback) => (args.includes(name) ? resolve(args[args.indexOf(name) + 1]) : fallback)
const bin = opt('--bin', join(compiler, 'build/molten'))
const out = opt('--out', join(compiler, 'build/test/live'))
const png = opt('--png', join(out, 'tick.png'))
let failed = 0
const check = (name, condition, why = 'not as expected') => {
  if (condition) console.log(`pass  ${name}`)
  else { failed += 1; console.log(`FAIL  ${name}: ${String(why).replace(/\n/g, ' ').slice(0, 600)}`) }
}
const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms))

rmSync(out, { recursive: true, force: true })
mkdirSync(out, { recursive: true })
const entry = join(compiler, 'examples/gbc_game.mol')
const built = JSON.parse(spawnSync(bin, ['build', '--target', 'gbc', entry, '-o', join(out, 'play'), '--json'], { encoding: 'utf8' }).stdout || '{}')
check('the GBC example builds to play, with no replay in it', built.ok === true && existsSync(built.rom), JSON.stringify(built).slice(0, 400))

// --- The editor's side: a frames file it reads, stdin lines it writes, stdout lines it reads. ---

const frames = join(out, 'frames')
writeFileSync(frames, Buffer.alloc(64))
// The sound goes to a file, through SDL's disk driver, so it can be heard here as numbers: the boot ROM's chime, then none
// while paused.
const sound = join(out, 'sound.raw')
const child = spawn(bin, ['play', 'gbc', built.rom, '--frames', frames, '--entry', entry], { stdio: ['pipe', 'pipe', 'pipe'], env: { ...process.env, SDL_AUDIO_DRIVER: 'disk', SDL_AUDIO_DISK_OUTPUT_FILE: sound } })
const pid = child.pid
let said = '', err = ''
child.stdout.on('data', (d) => { said += d })
child.stderr.on('data', (d) => { err += d })
let exited = null
child.on('exit', (code) => { exited = code })
const send = (line) => child.stdin.write(line + '\n')

function look() {
  const fd = openSync(frames, 'r')
  const head = Buffer.alloc(64)
  readSync(fd, head, 0, 64, 0)
  const [frame, width, height, tick, length] = [0, 1, 2, 3, 4].map((i) => head.readUInt32LE(i * 4))
  const pixels = Buffer.alloc(width * height * 4)
  if (pixels.length > 0) readSync(fd, pixels, 0, pixels.length, 64)
  closeSync(fd)
  return { frame, width, height, tick, length, pixels }
}
async function until(what, test, ms = 60000) {
  const end = Date.now() + ms
  for (;;) {
    const got = look()
    if (test(got)) return got
    if (Date.now() > end || exited !== null) throw new Error(`${what}: timed out at ${JSON.stringify({ ...got, pixels: undefined })}${exited !== null ? `, exited ${exited}: ${err}` : ''}`)
    await sleep(10)
  }
}
// Held: the tick asked for, and no new frame since, so it's the picture the tick stops on.
async function settled(what, test) {
  let got = await until(what, test)
  for (;;) {
    await sleep(40)
    const again = look()
    if (again.frame === got.frame) return got
    got = again
  }
}
async function heard(test, ms = 60000) {
  const end = Date.now() + ms
  while (Date.now() < end) {
    const line = said.split('\n').find(test)
    if (line) return line
    await sleep(20)
  }
  throw new Error(`no line on stdout: ${said}`)
}

// A PNG of one frame, BGRA rows to RGB.
function savePng(file, { width, height, pixels }) {
  const raw = Buffer.alloc((width * 3 + 1) * height)
  for (let y = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1) {
      const i = (y * width + x) * 4, o = y * (width * 3 + 1) + 1 + x * 3
      raw[o] = pixels[i + 2], raw[o + 1] = pixels[i + 1], raw[o + 2] = pixels[i]
    }
  }
  const chunk = (type, data) => {
    const b = Buffer.alloc(12 + data.length)
    b.writeUInt32BE(data.length, 0)
    b.write(type, 4, 'latin1')
    data.copy(b, 8)
    b.writeUInt32BE(crc32(b.subarray(4, 8 + data.length)), 8 + data.length)
    return b
  }
  const ihdr = Buffer.alloc(13)
  ihdr.writeUInt32BE(width, 0), ihdr.writeUInt32BE(height, 4), ihdr[8] = 8, ihdr[9] = 2
  mkdirSync(dirname(file), { recursive: true })
  writeFileSync(file, Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]))
}
const colours = (p) => new Set(Array.from({ length: p.length / 4 }, (_, i) => p.readUInt32LE(i * 4))).size

try {
  const first = await until('it draws', (f) => f.frame > 0 && f.tick > 30)
  check('frames come at the machine\'s own size, ticking in real time', first.width === 160 && first.height === 144 && first.length === first.tick, JSON.stringify({ ...first, pixels: undefined }))
  const heardAt = () => (existsSync(sound) ? readFileSync(sound) : Buffer.alloc(0))
  const loud = (b) => { let n = 0; for (let i = 0; i + 1 < b.length; i += 2) if (b.readInt16LE(i) !== 0) n += 1; return n }
  send('p 1')
  let held = await settled('it pauses', () => true)
  const pausedAt = heardAt().length
  await sleep(200)
  const still = look()
  check('pausing holds the tick', still.frame === held.frame && still.tick === held.tick && held.length === held.tick, `${held.tick} then ${still.tick}`)

  // Keys and ticks, a run at a time: each run's keys go down, its ticks are taken one by one, then they come up.
  // Z is A and the arrows the d-pad, as the design maps them; `m` maps Start to S.
  send('m Start S')
  const runs = [[['Right'], 40], [['Right', 'Z'], 30], [[], 20], [['Up', 'Z'], 45], [['Left'], 35], [['Down', 'X'], 30], [['S'], 10], [['Z'], 40], [[], 30]]
  const pictures = new Map()
  let tick = held.tick
  for (const [keys, n] of runs) {
    for (const k of keys) send(`k 1 ${k}`)
    for (let i = 0; i < n; i += 1) {
      send('n')
      const f = await settled(`tick ${tick + 1}`, (x) => x.tick === tick + 1)
      tick += 1
      pictures.set(tick, Buffer.from(f.pixels))
    }
    for (const k of keys) send(`k 0 ${k}`)
  }
  held = look()
  check('each n is one tick, and each goes on the tape', held.tick === tick && held.length === tick, JSON.stringify({ ...held, pixels: undefined }))
  savePng(png, held)
  check('a frame reads back as a real picture', colours(held.pixels) >= 4 && held.pixels.some((b, i) => i % 4 === 3 && b === 255), `${colours(held.pixels)} colours`)

  // Going back is a fresh start with the tape played again: the same tick shows the same picture.
  const back = held.tick - 200
  send(`g ${back}`)
  const there = await settled(`back to ${back}`, (f) => f.tick === back)
  check('going back lands on the tick asked for, tape kept', there.length === held.length, JSON.stringify({ ...there, pixels: undefined }))
  check('and shows that tick\'s picture, frame-exact', pictures.get(back)?.equals(there.pixels))
  send(`g ${back + 117}`)
  const on = await settled('on again', (f) => f.tick === back + 117)
  check('going forward on the tape is frame-exact too', pictures.get(back + 117)?.equals(on.pixels))
  send(`g ${held.tick}`)
  const end = await settled('to the end', (f) => f.tick === held.tick)
  check('and back at the end it\'s the same picture', end.pixels.equals(held.pixels))

  // A fifth of a second for what the device already took, then nothing, through the ticks and going back over the boot.
  const after = heardAt()
  check('it plays sound, through SDL3', loud(after.subarray(0, pausedAt)) > 1000, `${loud(after.subarray(0, pausedAt))} loud samples of ${pausedAt / 2}`)
  check('and is silent while paused and going to a tick', after.length > pausedAt + 48000 * 4 && loud(after.subarray(pausedAt + 48000 * 4 / 5)) === 0, `${loud(after.subarray(pausedAt + 48000 * 4 / 5))} loud samples after the pause`)

  send('d')
  const line = await heard((l) => l.startsWith(`tick ${held.tick} `))
  const asked = JSON.parse(line.slice(line.indexOf('{')))
  check('d gives the digest of the shown tick', /^[0-9a-f]{16}$/.test(asked.digest) && asked.frames === held.tick, line)

  const tape = join(out, 'tapes', 'viewport.replay.json')
  mkdirSync(dirname(tape), { recursive: true })
  send(`w ${tape}`)
  await heard((l) => l.startsWith('Saved the tape'))
  const saved = JSON.parse(readFileSync(tape, 'utf8'))
  check('w saves the tape as a replay of the entry, from power-on, with the ROM\'s sha256', saved.schema === 'molten-replay@1' && saved.target === 'gbc' && saved.frames === held.tick &&
    resolve(dirname(tape), saved.entry) === entry && saved.inputs.every((i) => i.set === 'input.pad') && saved.inputs.some((i) => i.value === 0x11) && saved.inputs.some((i) => i.value === 0x80) &&
    saved.rom === `sha256:${spawnSync('shasum', ['-a', '256', built.rom], { encoding: 'utf8' }).stdout.split(' ')[0]}`, JSON.stringify(saved).slice(0, 600))

  // l opens one at its start, paused, and it plays to the same picture.
  send(`l ${tape}`)
  await heard((l) => l.startsWith('Opened the tape'))
  const opened = await settled('opened', (f) => f.tick === 0 && f.length === held.tick)
  send(`g ${held.tick}`)
  const replayed = await settled('the opened tape played', (f) => f.tick === held.tick)
  check('l opens a tape at its start, and it plays to the same picture', opened.length === held.tick && replayed.pixels.equals(held.pixels))
  send('p 0')
  await until('it runs on, cutting the tape', (f) => f.tick > held.tick + 30)
  child.stdin.end()
  for (let i = 0; i < 100 && exited === null; i += 1) await sleep(50)
  check('closing stdin ends it', exited === 0, `exit ${exited}`)

  // The gate's side: the tape replays natively to the same digest, and the cartridge's run of it holds to that run.
  const native = JSON.parse(spawnSync(bin, ['replay', tape, '--json'], { encoding: 'utf8' }).stdout || '{}')
  check('molten replay gives the digest d gave', native.ok === true && native.digest === asked.digest && native.frames === held.tick, JSON.stringify(native).slice(0, 400))
  const stamped = spawnSync(bin, ['replay', tape, '--update'], { encoding: 'utf8' })
  check('and stamps it', stamped.status === 0 && JSON.parse(readFileSync(tape, 'utf8')).digest === asked.digest, stamped.stdout + stamped.stderr)
  const gate = spawnSync('sh', [join(compiler, 'test/replay_gate.sh'), 'gbc', entry, tape, join(out, 'gate'), String(held.tick)], { encoding: 'utf8', maxBuffer: 1 << 26 })
  const report = existsSync(join(out, 'gate/full/report.json')) ? JSON.parse(readFileSync(join(out, 'gate/full/report.json'), 'utf8')) : {}
  check('the replay gate proves the viewport tape on SameBoy, field by field', gate.status === 0 && report.different === 0 && report.compared > 0, `${gate.status} ${JSON.stringify(report).slice(0, 300)} ${gate.stderr.slice(-400)}`)
  // The gate's picture of the last tick is the viewport's: the tester draws 0RGB rows under a 70-byte BMP header. The
  // gate's cartridge stops at that tick and its screen settles, while the viewport's is the frame the machine drew as the
  // tick ran, so its top rows still show the scroll from before the game set it. Below that line they're the same.
  const bmp = existsSync(join(out, 'gate', `at${held.tick}.bmp`)) ? readFileSync(join(out, 'gate', `at${held.tick}.bmp`)) : Buffer.alloc(0)
  const rows = new Set()
  for (let i = 0; bmp.length >= 70 + 160 * 144 * 4 && i < 160 * 144; i += 1) {
    if (bmp[70 + i * 4 + 1] !== held.pixels[i * 4] || bmp[70 + i * 4 + 2] !== held.pixels[i * 4 + 1] || bmp[70 + i * 4 + 3] !== held.pixels[i * 4 + 2]) rows.add(Math.floor(i / 160))
  }
  const torn = rows.size === 0 ? 0 : Math.max(...rows) + 1
  check('and its picture of that tick is the viewport\'s, below the line where the game sets its scroll', bmp.length >= 70 + 160 * 144 * 4 && torn < 48, `rows 0 to ${torn - 1} differ`)
} catch (e) {
  check('the live mode plays', false, `${e.message} ${err.slice(-400)}`)
} finally {
  if (exited === null) process.kill(pid)
}
console.log(failed === 0 ? `live: all passed, a frame at ${png}` : `live: ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
