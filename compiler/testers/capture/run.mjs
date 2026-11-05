// Run one pinned tester process through all requested native video frames.
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { existsSync, linkSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, unlinkSync, writeFileSync } from 'node:fs'
import { dirname, isAbsolute, join, resolve } from 'node:path'
import { deflateSync } from 'node:zlib'

const [requestPath, summaryPath] = process.argv.slice(2)
if (!requestPath || !summaryPath || process.argv.length !== 4) process.exit(2)
const summary = { schema: 'molten-capture@1', ok: false, frames: [], errors: [] }
let temp
const hash = path => createHash('sha256').update(readFileSync(path)).digest('hex')
function crc(data) {
  let n = 0xffffffff
  for (const b of data) { n ^= b; for (let i = 0; i < 8; i++) n = (n >>> 1) ^ ((n & 1) ? 0xedb88320 : 0) }
  return (n ^ 0xffffffff) >>> 0
}
function chunk(type, data) {
  const t = Buffer.from(type), size = Buffer.alloc(4), sum = Buffer.alloc(4)
  size.writeUInt32BE(data.length); sum.writeUInt32BE(crc(Buffer.concat([t, data])))
  return Buffer.concat([size, t, data, sum])
}
function png(path, expectedW, expectedH) {
  const data = readFileSync(path)
  const match = /^P6\n(\d+) (\d+)\n255\n/.exec(data.toString('latin1', 0, 64))
  if (!match) throw Error('tester returned an invalid frame header')
  const w = Number(match[1]), h = Number(match[2]), header = match[0]
  if (!w || !h || w > 1024 || h > 1024 || (expectedW && expectedW !== w) || (expectedH && expectedH !== h)) throw Error(`tester returned ${w}x${h}; requested size does not match`)
  if (data.length !== Buffer.byteLength(header) + w * h * 3) throw Error('tester returned an invalid frame')
  const rows = Buffer.alloc((w * 4 + 1) * h)
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const src = header.length + (y * w + x) * 3, dst = y * (w * 4 + 1) + 1 + x * 4
    rows[dst] = data[src]; rows[dst + 1] = data[src + 1]; rows[dst + 2] = data[src + 2]; rows[dst + 3] = 255
  }
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 6
  return { width: w, height: h, data: Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]) }
}
function absolute(value, name) { if (typeof value !== 'string' || !isAbsolute(value)) throw Error(`${name} must be an absolute path`); return value }
try {
  const req = JSON.parse(readFileSync(requestPath, 'utf8'))
  for (const field of ['entry', 'target', 'exact']) summary[field] = req[field]
  if (req.schema !== 'molten-capture-request@1') throw Error('unsupported request schema')
  absolute(req.entry, 'entry'); absolute(req.output, 'output'); absolute(req.scratch, 'scratch'); absolute(req.rom, 'rom'); absolute(req.tester, 'tester')
  const family = ['gb', 'gbc'].includes(req.target) ? 'sameboy' : req.target === 'gba' ? 'mgba' : req.target === 'snes' ? 'ares16' : null
  if (!family) throw Error(`unsupported tester target: ${req.target}`)
  if (req.exact !== false) throw Error('exact mode is not proven for this tester')
  for (const key of ['camera', 'object', 'input', 'seed']) if (req[key] !== undefined) throw Error(`${key} is not supported by this tester route`)
  for (const key of ['width', 'height']) if (req[key] !== undefined && (!Number.isInteger(req[key]) || req[key] < 1 || req[key] > 1024)) throw Error(`invalid ${key}`)
  const [w, h] = family === 'sameboy' ? [160, 144] : family === 'mgba' ? [240, 160] : [0, 0]
  if (w && ((req.width !== undefined && req.width !== w) || (req.height !== undefined && req.height !== h))) throw Error(`native resolution is ${w}x${h}; resizing is unsupported`)
  if (!Array.isArray(req.at) || !req.at.length || req.at.length > 1000 || req.at.some((n, i) => !Number.isSafeInteger(n) || n < 0 || n > 1000000 || (i && n <= req.at[i-1]))) throw Error('at must be sorted unique video frames within 0..1000000 (maximum 1000)')
  if (family === 'ares16' && req.at.length > 200) throw Error('ares16 capture accepts at most 200 frames')
  if (req.at.length * w * h > 268435456) throw Error('capture exceeds pixel budget')
  summary.route = family; summary.tickDomain = 'emulator-video-frame'; summary.width = w; summary.height = h
  summary.rom = 'sha256:' + hash(req.rom); summary.tester = 'sha256:' + hash(req.tester)
  summary.sourceIdentity = 'unverified'; summary.inputIdentity = 'embedded-in-rom-only'
  if (req.expectedSource !== undefined) {
    if (typeof req.expectedSource !== 'string' || req.expectedSource.replace(/^sha256:/, '') !== hash(req.entry)) throw Error('entry source identity mismatch')
    summary.sourceIdentity = 'entry-sha256-only'; summary.entrySha256 = 'sha256:' + hash(req.entry)
  }
  if (req.expectedRom && req.expectedRom.replace(/^sha256:/, '') !== summary.rom.slice(7)) throw Error('ROM identity mismatch')
  if (req.tape !== undefined && family !== 'sameboy') throw Error('tape is not supported by this tester route')
  const version = spawnSync(req.tester, ['--keel-capture-version'], { encoding: 'utf8', timeout: 5000, maxBuffer: 4096 })
  if (version.error || version.status !== 0 || version.stdout.trim() !== `keel-${family}-capture@1`) throw Error('tester lacks the required keel capture extension version 1')
  mkdirSync(req.output, { recursive: true }); mkdirSync(req.scratch, { recursive: true })
  for (const tick of req.at) { const path = join(req.output, `frame-${tick}.png`); if (existsSync(path)) throw Error(`output already exists: ${path}`) }
  temp = mkdtempSync(join(req.scratch, 'keel-frames-'))
  let args
  if (family === 'sameboy') {
    absolute(req.boot, 'boot'); summary.boot = 'sha256:' + hash(req.boot)
    let padFile = '-'
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'molten-replay@1' || tape.target !== req.target || tape.rom !== summary.rom || typeof tape.entry !== 'string' || resolve(dirname(req.tape), tape.entry) !== resolve(req.entry)) throw Error('tape ROM, target or entry identity mismatch')
      if (!Number.isSafeInteger(tape.frames) || tape.frames < 0 || tape.frames > 1000000 || !Array.isArray(tape.inputs)) throw Error('invalid tape frames or inputs')
      const pads = Buffer.alloc(tape.frames); let last = 0, previous = 0
      for (const item of tape.inputs) {
        if (!item || item.set !== 'input.pad' || !Number.isSafeInteger(item.frame) || item.frame < previous || item.frame >= tape.frames || !Number.isSafeInteger(item.value) || item.value < 0 || item.value > 255 || (item.value & 3) === 3 || (item.value & 12) === 12) throw Error('invalid or unsupported tape input')
        pads.fill(last, previous, item.frame); previous = item.frame; last = item.value
      }
      pads.fill(last, previous); padFile = join(temp, 'pads'); writeFileSync(padFile, pads)
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-entry'; summary.tapeTickDomain = 'game-input-read'
    }
    args = [req.target, req.rom, req.boot, temp, padFile]
  }
  else if (family === 'ares16') args = [req.target, req.rom, temp]
  else args = [req.rom, temp]
  const result = spawnSync(req.tester, [...args, ...req.at.map(String)], { encoding: 'utf8', timeout: 120000, maxBuffer: 1024 * 1024 })
  if (result.error || result.status !== 0) throw Error(`${family} capture failed: ${result.error?.message || result.stderr || `exit ${result.status}`}`)
  const pending = req.at.map(tick => ({ tick, path: join(req.output, `frame-${tick}.png`), ...png(join(temp, `frame-${tick}.ppm`), req.width || w, req.height || h) }))
  const actualW = pending[0].width, actualH = pending[0].height
  if (pending.some(x => x.width !== actualW || x.height !== actualH) || actualW * actualH * pending.length > 268435456) throw Error('frame sizes differ or exceed the pixel budget')
  summary.width = actualW; summary.height = actualH
  for (const item of pending) if (existsSync(item.path)) throw Error(`output already exists: ${item.path}`)
  const written = []
  try {
    for (const item of pending) {
      const staged = join(req.output, `.keel-${process.pid}-${item.tick}.tmp`)
      writeFileSync(staged, item.data, { flag: 'wx' }); written.push(staged)
      linkSync(staged, item.path); written.push(item.path); unlinkSync(staged)
    }
  } catch (e) { for (const file of written) rmSync(file, { force: true }); throw e }
  summary.frames = pending.map(({ tick, path }) => ({ tick, path, camera: null, objects: [], visibility: 'unknown', errors: [] }))
  summary.ok = true
} catch (e) { summary.errors.push(e.message) }
finally { if (temp) rmSync(temp, { recursive: true, force: true }) }
const summaryFile = resolve(summaryPath), stagedSummary = `${summaryFile}.${process.pid}.tmp`
try {
  writeFileSync(stagedSummary, JSON.stringify(summary) + '\n', { flag: 'wx' }); renameSync(stagedSummary, summaryFile)
} catch { rmSync(stagedSummary, { force: true }); process.exitCode = 2 }
if (!summary.ok) process.exitCode = 1
