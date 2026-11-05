// Run the existing ares tester at bounded video-frame stops. The ROM owns its replay.
import { createHash, randomBytes } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { readFileSync, renameSync, unlinkSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { deflateSync } from 'node:zlib'

function atomicWrite(path, bytes) {
  const temporary = `${path}.tmp-${randomBytes(12).toString('hex')}`
  try { writeFileSync(temporary, bytes, { flag: 'wx' }); renameSync(temporary, path) }
  finally { try { unlinkSync(temporary) } catch (e) { if (e.code !== 'ENOENT') throw e } }
}
const [requestPath, summaryPath] = process.argv.slice(2).map(x => resolve(x))
const req = JSON.parse(readFileSync(requestPath, 'utf8'))
const summary = { schema: 'molten-capture@1', ok: false, entry: req.entry, target: req.target, exact: req.exact,
  width: req.width, height: req.height, frames: [], errors: [], route: 'ares', tickDomain: 'emulator-video-frame' }
function crc(bytes) {
  let n = 0xffffffff
  for (const b of bytes) { n ^= b; for (let i = 0; i < 8; i++) n = (n >>> 1) ^ ((n & 1) ? 0xedb88320 : 0) }
  return (n ^ 0xffffffff) >>> 0
}
function chunk(type, bytes) {
  const t = Buffer.from(type), size = Buffer.alloc(4), sum = Buffer.alloc(4)
  size.writeUInt32BE(bytes.length); sum.writeUInt32BE(crc(Buffer.concat([t, bytes])))
  return Buffer.concat([size, t, bytes, sum])
}
function pngFromPpm(path) {
  const ppm = readFileSync(path)
  const match = /^P6\s+(\d+)\s+(\d+)\s+255\s/.exec(ppm.toString('latin1', 0, Math.min(100, ppm.length)))
  if (!match) throw Error('ares returned an invalid PPM')
  const width = Number(match[1]), height = Number(match[2]), offset = Buffer.byteLength(match[0])
  if (req.sizeAuto && !req.width && !req.height) {
    if (!width || !height || width > 4096 || height > 4096 || width * height * req.at.length > 268435456) throw Error('ares native raster exceeds capture limits')
    req.width = width; req.height = height
    summary.width = width; summary.height = height; summary.sizeSource = 'tester-native'
  }
  if (width !== req.width || height !== req.height) throw Error(`ares returned ${width}x${height}; requested ${req.width}x${req.height}`)
  if (ppm.length !== offset + width * height * 3) throw Error('ares returned a truncated PPM')
  const rows = Buffer.alloc((width * 4 + 1) * height)
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const src = offset + (y * width + x) * 3, dst = y * (width * 4 + 1) + 1 + x * 4
    rows[dst] = ppm[src]; rows[dst + 1] = ppm[src + 1]; rows[dst + 2] = ppm[src + 2]; rows[dst + 3] = 255
  }
  const header = Buffer.alloc(13); header.writeUInt32BE(width); header.writeUInt32BE(height, 4); header[8] = 8; header[9] = 6
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', header), chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))])
}
try {
  const digest = createHash('sha256').update(readFileSync(req.rom)).digest('hex')
  summary.rom = 'sha256:' + digest
  summary.tester = 'sha256:' + createHash('sha256').update(readFileSync(req.tester)).digest('hex')
  summary.replayIdentity = !req.input ? 'none' : req.expectedRom ? 'rom-sha256' : 'entry-and-target-only'
  if (req.expectedRom && req.expectedRom !== summary.rom) throw Error('replay ROM identity does not match the built ROM')
  for (const tick of req.at) {
    const prefix = join(req.scratch, `ares-${tick}`)
    const run = spawnSync(req.tester, [req.target, req.rom, prefix, String(tick)], { encoding: 'utf8', timeout: 120000, maxBuffer: 1024 * 1024 })
    if (run.error || run.status !== 0) throw Error(`ares tester failed at video frame ${tick}: ${run.error?.message ?? run.stderr ?? run.status}`)
    const path = join(req.output, `frame-${tick}.png`)
    atomicWrite(path, pngFromPpm(prefix + '.ppm'))
    summary.frames.push({ tick, path, tickDomain: 'emulator-video-frame', camera: null, objects: [], visibility: 'unknown', errors: [] })
  }
  summary.ok = true
} catch (e) { summary.errors.push(e.message) }
writeFileSync(summaryPath, JSON.stringify(summary))
process.exitCode = summary.ok ? 0 : 1
