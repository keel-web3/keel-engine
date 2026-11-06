// Run one pinned tester process through all requested native video frames.
import { createHash, randomBytes } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { runOwned } from './owned-child.mjs'
import { closeSync, copyFileSync, existsSync, linkSync, mkdirSync, mkdtempSync, openSync, readFileSync, readSync, renameSync, rmSync, statSync, statfsSync, unlinkSync, writeFileSync } from 'node:fs'
import { dirname, extname, isAbsolute, join, resolve } from 'node:path'
import { homedir } from 'node:os'
import { fileURLToPath } from 'node:url'
import { deflateSync } from 'node:zlib'

const [requestPath, summaryPath] = process.argv.slice(2)
if (!requestPath || !summaryPath || process.argv.length !== 4) process.exit(2)
const summary = { schema: 'molten-capture@1', ok: false, frames: [], errors: [] }
let temp
const hash = path => {
  const digest = createHash('sha256'), fd = openSync(path, 'r'), buffer = Buffer.alloc(65536)
  try { for (let n; (n = readSync(fd, buffer, 0, buffer.length, null)) > 0;) digest.update(buffer.subarray(0,n)) }
  finally { closeSync(fd) }
  return digest.digest('hex')
}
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
  if (!w || !h || w > 2048 || h > 2048 || (expectedW && expectedW !== w) || (expectedH && expectedH !== h)) throw Error(`tester returned ${w}x${h}; requested size does not match`)
  if (data.length !== Buffer.byteLength(header) + w * h * 3) throw Error('tester returned an invalid frame')
  const rows = Buffer.alloc((w * 4 + 1) * h)
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const src = header.length + (y * w + x) * 3, dst = y * (w * 4 + 1) + 1 + x * 4
    rows[dst] = data[src]; rows[dst + 1] = data[src + 1]; rows[dst + 2] = data[src + 2]; rows[dst + 3] = 255
  }
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 6
  return { width: w, height: h, data: Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]) }
}
function nativePng(path, expectedW, expectedH) {
  const data = readFileSync(path)
  if (data.length < 24 || !data.subarray(0,8).equals(Buffer.from('89504e470d0a1a0a','hex')) || data.toString('ascii',12,16) !== 'IHDR') throw Error('tester returned an invalid PNG')
  const width=data.readUInt32BE(16), height=data.readUInt32BE(20)
  if (!width || !height || width > 2048 || height > 2048 || (expectedW && expectedW !== width) || (expectedH && expectedH !== height)) throw Error(`tester returned ${width}x${height}; requested size does not match`)
  return {width,height,data}
}
function absolute(value, name) { if (typeof value !== 'string' || !isAbsolute(value)) throw Error(`${name} must be an absolute path`); return value }
try {
  const req = JSON.parse(readFileSync(requestPath, 'utf8'))
  for (const field of ['entry', 'target', 'exact']) summary[field] = req[field]
  if (req.schema !== 'molten-capture-request@1') throw Error('unsupported request schema')
  absolute(req.entry, 'entry'); absolute(req.output, 'output'); absolute(req.scratch, 'scratch'); absolute(req.rom, 'rom'); absolute(req.tester, 'tester')
  const family = ['gb', 'gbc'].includes(req.target) ? 'sameboy' : req.target === 'gba' ? 'mgba' : ['snes', 'md'].includes(req.target) ? 'ares16' : req.target === 'n64' ? 'ares-n64' : req.target === 'ds' ? 'melonds' : req.target === 'ps1' ? 'pcsx' : req.target === 'psp' ? 'ppsspp' : ['gamecube','wii'].includes(req.target) ? 'dolphin' : ['3ds','new3ds'].includes(req.target) ? 'azahar' : req.target === 'dreamcast' ? 'flycast' : req.target === 'wiiu' ? 'cemu' : req.target === 'ps3' ? 'rpcs3' : req.target === 'ps2' ? 'pcsx2' : req.target === 'xbox' ? 'xemu' : req.target === 'xbox360' ? 'xenia' : null
  if (!family) throw Error(`unsupported tester target: ${req.target}`)
  if (['cemu','rpcs3','pcsx2','xemu','xenia'].includes(family)) {
    const allowed = new Set(['schema','entry','target','exact','output','sizeAuto','width','height','at','rom','tester','scratch','expectedRom','expectedSource'])
    for (const key of Object.keys(req)) if (!allowed.has(key)) throw Error(`unsupported ${family === 'cemu' ? 'Cemu' : family === 'rpcs3' ? 'RPCS3' : family} request field: ${key}`)
    if (req.sizeAuto !== undefined && typeof req.sizeAuto !== 'boolean') throw Error('sizeAuto must be boolean')
  }
  if (req.exact !== false) throw Error('exact mode is not proven for this tester')
  for (const key of ['camera', 'object', 'seed']) if (req[key] !== undefined) throw Error(`${key} is not supported by this tester route`)
  for (const key of ['width', 'height']) if (req[key] !== undefined && (!Number.isInteger(req[key]) || req[key] < 1 || req[key] > 2048)) throw Error(`invalid ${key}`)
  const [w, h] = family === 'sameboy' ? [160, 144] : family === 'mgba' ? [240, 160] : family === 'ppsspp' ? [480, 272] : family === 'azahar' ? [400, 480] : [0, 0]
  if (w && ((req.width !== undefined && req.width !== w) || (req.height !== undefined && req.height !== h))) throw Error(`native resolution is ${w}x${h}; resizing is unsupported`)
  if (!Array.isArray(req.at) || !req.at.length || req.at.length > 1000 || req.at.some((n, i) => !Number.isSafeInteger(n) || n < 0 || n > 1000000 || (i && n <= req.at[i-1]))) throw Error('at must be sorted unique video frames within 0..1000000 (maximum 1000)')
  if (['ares16', 'ares-n64'].includes(family) && req.at.length > 200) throw Error(`${family} capture accepts at most 200 frames`)
  if (['dolphin','azahar','flycast','cemu','rpcs3'].includes(family) && req.at.length > 64) throw Error(`${family} capture accepts at most 64 frames or fields`)
  if (['pcsx2','xemu','xenia'].includes(family) && req.at.length > 128) throw Error(`${family} capture accepts at most 128 presentations`)
  if (req.at.length * w * h > 268435456) throw Error('capture exceeds pixel budget')
  summary.route = family; summary.tickDomain = 'emulator-video-frame'; summary.width = w; summary.height = h
  summary.rom = 'sha256:' + hash(req.rom); summary.tester = 'sha256:' + hash(req.tester)
  summary.sourceIdentity = 'unverified'; summary.inputIdentity = 'embedded-in-rom-only'
  if (req.expectedSource !== undefined) {
    if (typeof req.expectedSource !== 'string' || req.expectedSource.replace(/^sha256:/, '') !== hash(req.entry)) throw Error('entry source identity mismatch')
    summary.sourceIdentity = 'entry-sha256-only'; summary.entrySha256 = 'sha256:' + hash(req.entry)
  }
  if (req.expectedRom && req.expectedRom.replace(/^sha256:/, '') !== summary.rom.slice(7)) throw Error('ROM identity mismatch')
  if (req.inputReceipt !== undefined && req.input === undefined) throw Error('inputReceipt requires input')
  if (req.input !== undefined) {
    if (req.tape !== undefined) throw Error('input and tape cannot be combined')
    absolute(req.input, 'input'); absolute(req.inputReceipt, 'inputReceipt')
    const receipt = JSON.parse(readFileSync(req.inputReceipt, 'utf8'))
    const input = JSON.parse(readFileSync(req.input, 'utf8'))
    if (input.schema !== 'molten-replay@1' || receipt.schema !== 'molten-embedded-input@1' || receipt.target !== req.target || receipt.rom !== summary.rom || receipt.input !== 'sha256:' + hash(req.input) || receipt.entry !== 'sha256:' + hash(req.entry)) throw Error('embedded input receipt identity mismatch')
    if (input.target !== undefined && input.target !== req.target) throw Error('input target does not match capture target')
    if (input.entry !== undefined && (typeof input.entry !== 'string' || resolve(dirname(req.input), input.entry) !== resolve(req.entry))) throw Error('input entry does not match capture entry')
    summary.inputIdentity = 'caller-supplied-builder-receipt'; summary.input = receipt.input
  }
  if (req.tape !== undefined && family !== 'sameboy' && family !== 'mgba' && family !== 'ares16' && family !== 'ares-n64' && family !== 'melonds' && family !== 'ppsspp' && family !== 'dolphin' && family !== 'azahar' && family !== 'flycast') throw Error('tape is not supported by this tester route')
  const wslBridge = family === 'xenia' && process.platform === 'linux' ? await import('./xenia-wsl-core.mjs') : null
  if (wslBridge && wslBridge.bridgeRequested()) {
    const core=wslBridge.bridgeCore()
    summary.tickDomain='xenia-d3d12-guest-presentation';summary.renderer='xenia-d3d12-guest-texture';summary.inputIdentity='none'
    summary.core='sha256:'+core.sha256;summary.coreSource=core.source
    if (summary.tester !== 'sha256:'+core.sha256 || !readFileSync(req.tester+'.json').equals(core.receipt)) throw Error('Xenia tester alias does not match the configured Windows core and receipt')
    const bridge=join(dirname(fileURLToPath(import.meta.url)),'windows-xenia-bridge','bridge.mjs')
    if (!existsSync(bridge)) throw Error('the Windows Xenia bridge is unavailable')
    mkdirSync(req.output,{recursive:true});mkdirSync(req.scratch,{recursive:true})
    for (const tick of req.at) if (existsSync(join(req.output,`frame-${tick}.png`))) throw Error(`output already exists: ${join(req.output,`frame-${tick}.png`)}`)
    temp=mkdtempSync(join(req.scratch,'keel-xenia-request-'))
    const bridgeSummary=join(temp,'summary.json')
    const child=await runOwned(process.execPath,[bridge,resolve(requestPath),bridgeSummary],200000,25000)
    let result
    try {
      if (existsSync(bridgeSummary) && statSync(bridgeSummary).size > 1048576) throw Error('Xenia bridge summary exceeds limit')
      result=existsSync(bridgeSummary) ? JSON.parse(readFileSync(bridgeSummary,'utf8')) : null
    }
    catch (e) { if (child.status === 0) for (const tick of req.at) rmSync(join(req.output,`frame-${tick}.png`),{force:true});throw e }
    if (child.error || child.status !== 0 || !result?.ok) {
      if (result?.ok || (child.status === 0 && !result)) for (const tick of req.at) rmSync(join(req.output,`frame-${tick}.png`),{force:true})
      throw Error(`xenia bridge failed: ${child.error || result?.errors?.join('; ') || child.stderr || `exit ${child.status}`}`)
    }
    try {
      if (result.schema !== 'molten-capture@1' || result.target !== 'xbox360' || result.exact !== false || result.route !== 'xenia' || result.tickDomain !== 'xenia-d3d12-guest-presentation' || result.entry !== req.entry || result.rom !== summary.rom || result.tester !== summary.tester || result.core !== summary.tester || result.coreSource !== core.source || result.sourceIdentity !== summary.sourceIdentity || (req.expectedSource !== undefined && result.entrySha256 !== summary.entrySha256) || !Array.isArray(result.frames) || result.frames.length !== req.at.length) throw Error('Xenia bridge returned a mismatched summary')
      let pixels=0
      for (let i=0;i<req.at.length;i++) {
        const frame=result.frames[i],path=resolve(req.output,`frame-${req.at[i]}.png`)
        if (frame.tick !== req.at[i] || frame.path !== path) throw Error('Xenia bridge returned an invalid frame path')
        const picture=nativePng(path,req.width||0,req.height||0);pixels+=picture.width*picture.height
        if (picture.width !== frame.width || picture.height !== frame.height || pixels > 268435456) throw Error('Xenia bridge returned invalid frame dimensions')
      }
      Object.assign(summary,result)
    } catch (e) { for (const tick of req.at) rmSync(join(req.output,`frame-${tick}.png`),{force:true});throw e }
  } else {
  const requiredVersion = family === 'azahar' ? 3 : ['mgba', 'ares16', 'ares-n64', 'melonds', 'ppsspp', 'dolphin'].includes(family) ? 2 : 1
  const t05 = ['pcsx2','xemu','xenia'].includes(family)
  if (family === 'xenia' && process.platform !== 'win32') throw Error('Xenia D3D12 capture requires Windows')
  const python = process.platform === 'win32' ? 'python' : 'python3'
  const t05runner = t05 ? join(dirname(fileURLToPath(import.meta.url)),family,'run.py') : undefined
  const version = t05 ? spawnSync(python, [t05runner,'--keel-capture-version'], { encoding:'utf8',timeout:5000,maxBuffer:4096 }) : spawnSync(req.tester, ['--keel-capture-version'], { encoding: 'utf8', timeout: 5000, maxBuffer: 4096 })
  const versionOutput = (version.stdout || '').trim()
  const versionLine = family === 'rpcs3' ? versionOutput.split('\n').at(-1) : versionOutput
  if (version.error || version.status !== 0 || versionLine !== `keel-${family}-capture@${requiredVersion}`) throw Error(`tester lacks required capture extension keel-${family}-capture@${requiredVersion}`)
  mkdirSync(req.output, { recursive: true }); mkdirSync(req.scratch, { recursive: true })
  for (const tick of req.at) { const path = join(req.output, `frame-${tick}.png`); if (existsSync(path)) throw Error(`output already exists: ${path}`) }
  temp = mkdtempSync(join(req.scratch, 'keel-frames-'))
  let args, command = req.tester, childCwd, t05Result
  if (t05) {
    args=[]
    const domain={pcsx2:'pcsx2-gs-presentation',xemu:'xemu-frontend-presentation',xenia:'xenia-d3d12-guest-presentation'}[family]
    summary.tickDomain=domain; summary.inputIdentity='none'
    summary.renderer=family === 'pcsx2' ? 'pcsx2-vulkan-merged-gs' : family === 'xemu' ? 'xemu-sdl-offscreen-guest-texture' : 'xenia-d3d12-guest-texture'
    const core = family === 'pcsx2' ? req.tester+'.bundle' : family === 'xenia' ? req.tester+'.exe' : req.tester
    const request = {schema:`keel-${family}-capture-request@1`,tester:core,rom:req.rom,output:temp,at:req.at}
    const fields = family === 'pcsx2' ? {bios:'KEEL_CAPTURE_PS2_BIOS'} : family === 'xemu' ? {qemuImg:'KEEL_CAPTURE_XEMU_QEMU_IMG',bootrom:'KEEL_CAPTURE_XEMU_BOOTROM',flashrom:'KEEL_CAPTURE_XEMU_FLASHROM',disk:'KEEL_CAPTURE_XEMU_DISK'} : {}
    for (const [field,variable] of Object.entries(fields)) { if (!process.env[variable]) throw Error(`${family} requires owner-local ${variable}`); request[field]=absolute(process.env[variable],variable) }
    if (req.width !== undefined || req.height !== undefined) { if (!req.width || !req.height) throw Error('width and height must both be specified'); request.width=req.width;request.height=req.height }
    const path=join(temp,'request.json');writeFileSync(path,JSON.stringify(request))
    process.env.TMPDIR=temp
    if (process.platform === 'win32') { process.env.TEMP=temp; process.env.TMP=temp }
    const child=await runOwned(python,[t05runner,path],160000,5000,{stdoutLimit:1048576})
    try { t05Result=JSON.parse(child.stdout) } catch { /* A failed child may not return JSON. */ }
    if (child.error || child.status !== 0) {
      const detail=Array.isArray(t05Result?.errors) ? t05Result.errors.filter(e=>typeof e==='string').join('; ') : ''
      throw Error(`${family} capture failed: ${child.error || detail || child.stderr || `exit ${child.status}`}`)
    }
    if (!t05Result) throw Error(`${family} returned an invalid summary`)
    if (!t05Result.ok || t05Result.schema !== `keel-${family}-capture@1` || t05Result.rom !== summary.rom.slice(7) || t05Result.core !== summary.tester.slice(7) || t05Result.tickDomain !== domain || !Array.isArray(t05Result.frames) || t05Result.frames.length !== req.at.length || t05Result.frames.some((f,i)=>f.tick !== req.at[i])) throw Error(`${family} returned a mismatched summary`)
    summary.coreSource=t05Result.source; summary.core='sha256:'+t05Result.core
  }
  else if (family === 'sameboy') {
    absolute(req.boot, 'boot'); summary.boot = 'sha256:' + hash(req.boot)
    let padFile = '-'
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'molten-replay@1' || tape.target !== req.target || tape.rom !== summary.rom || typeof tape.entry !== 'string' || (resolve(dirname(req.tape), tape.entry) !== resolve(req.entry) && summary.sourceIdentity !== 'entry-sha256-only')) throw Error('tape ROM, target or entry identity mismatch')
      if (!Number.isSafeInteger(tape.frames) || tape.frames < 0 || tape.frames > 1000000 || !Array.isArray(tape.inputs)) throw Error('invalid tape frames or inputs')
      const pads = Buffer.alloc(tape.frames); let last = 0, previous = 0
      for (const item of tape.inputs) {
        if (!item || item.set !== 'input.pad' || !Number.isSafeInteger(item.frame) || item.frame < previous || item.frame >= tape.frames || !Number.isSafeInteger(item.value) || item.value < 0 || item.value > 255 || (item.value & 3) === 3 || (item.value & 12) === 12) throw Error('invalid or unsupported tape input')
        pads.fill(last, previous, item.frame); previous = item.frame; last = item.value
      }
      pads.fill(last, previous); padFile = join(temp, 'pads'); writeFileSync(padFile, pads)
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = resolve(dirname(req.tape), tape.entry) === resolve(req.entry) ? 'rom-sha256-and-entry-path' : 'rom-sha256-and-current-entry-sha256'; summary.tapeTickDomain = 'game-input-read'
    }
    args = [req.target, req.rom, req.boot, temp, padFile]
  }
  else if (family === 'mgba' || family === 'melonds') {
    let padFile = '-'
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'keel-controller-tape@1' || tape.target !== req.target || tape.rom !== summary.rom || tape.tickDomain !== 'emulator-video-frame' || !Number.isSafeInteger(tape.frames) || tape.frames <= req.at[req.at.length-1] || tape.frames > 1000001 || !Array.isArray(tape.inputs)) throw Error('invalid controller tape identity or frame domain')
      const pads = Buffer.alloc(tape.frames * 2); let from = 0, held = 0
      for (const event of tape.inputs) {
        if (!event || Object.keys(event).some(k => k !== 'frame' && k !== 'buttons') || !Number.isSafeInteger(event.frame) || event.frame < from || event.frame >= tape.frames || !Number.isSafeInteger(event.buttons) || event.buttons < 0 || event.buttons > (family === 'mgba' ? 1023 : 4095)) throw Error('invalid controller tape input')
        while (from < event.frame) { pads.writeUInt16LE(held, from * 2); from++ }
        held = event.buttons
      }
      while (from < tape.frames) { pads.writeUInt16LE(held, from * 2); from++ }
      padFile = join(temp, 'pads'); writeFileSync(padFile, pads)
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-video-frame-controller-tape'; summary.tapeTickDomain = 'emulator-video-frame'
    }
    args = [req.rom, temp, padFile]
  }
  else if (family === 'pcsx') {
    absolute(req.emulator, 'emulator'); absolute(req.boot, 'boot')
    summary.emulator = 'sha256:' + hash(req.emulator); summary.boot = 'sha256:' + hash(req.boot)
    summary.adapterScript = 'sha256:' + hash(join(dirname(req.tester), 'pcsx_capture.lua'))
    writeFileSync(join(temp,'capture-config.lua'), `OUT=${JSON.stringify(temp)}\nFRAMES={${req.at.join(',')}}\n`)
    args = [req.rom, temp, req.emulator, req.boot]
  }
  else if (family === 'ares16' || family === 'ares-n64' || family === 'ppsspp') {
    let padFile = '-'
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'keel-controller-tape@1' || tape.target !== req.target || tape.rom !== summary.rom || tape.tickDomain !== (family === 'ppsspp' ? 'emulator-display-flip' : 'emulator-video-frame') || !Number.isSafeInteger(tape.frames) || tape.frames <= req.at[req.at.length-1] || tape.frames > 1000001 || !Array.isArray(tape.inputs)) throw Error('invalid controller tape identity or frame domain')
      const masks = { md: 0x23ff, snes: 0x3dbf, n64: 0x3ee3f, psp: 0xf3f9 }
      const allowed = masks[req.target]
      const pads = Buffer.alloc(tape.frames * 4); let from = 0, held = 0
      for (const event of tape.inputs) {
        if (!event || Object.keys(event).some(k => k !== 'frame' && k !== 'buttons') || !Number.isSafeInteger(event.frame) || event.frame < from || event.frame >= tape.frames || !Number.isSafeInteger(event.buttons) || event.buttons < 0 || event.buttons >= 2 ** 18 || (event.buttons & ~allowed) !== 0) throw Error('invalid controller tape input')
        while (from < event.frame) { pads.writeUInt32LE(held, from * 4); from++ }
        held = event.buttons
      }
      while (from < tape.frames) { pads.writeUInt32LE(held, from * 4); from++ }
      padFile = join(temp, 'pads'); writeFileSync(padFile, pads)
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-controller-tape'; summary.tapeTickDomain = tape.tickDomain
    }
    if (family === 'ppsspp') {
      absolute(req.assets, 'assets'); if (!existsSync(join(req.assets, 'flash0'))) throw Error('PPSSPP assets/flash0 is unavailable')
      summary.assetsIdentity = 'caller-supplied-local-assets'; process.env.KEEL_PSP_ASSETS = req.assets
      const romSize = statSync(req.rom).size
      if (romSize > 256 * 1024 * 1024) throw Error('PSP ROM exceeds the 256 MiB temporary-copy limit')
      const fs = statfsSync(temp)
      if (fs.bavail * fs.bsize < romSize + 64 * 1024 * 1024) throw Error('insufficient scratch space for PSP ROM')
      const localRom = join(temp, 'game' + extname(req.rom)); copyFileSync(req.rom, localRom)
      args = ['--root', temp, '--graphics=software', '--timeout=110', localRom]
      summary.tickDomain = 'emulator-display-flip'; summary.renderer = 'ppsspp-software'
      process.env.KEEL_PSP_OUT = temp; process.env.KEEL_PSP_FRAMES = req.at.join(',')
      if (padFile !== '-') process.env.KEEL_PSP_PADS = padFile
      else delete process.env.KEEL_PSP_PADS
      process.env.KEEL_PSP_MEMSTICK = join(temp, 'memstick')
    } else args = family === 'ares16' ? [req.target, req.rom, temp, padFile] : [req.rom, temp, padFile]
  }
  else if (family === 'flycast') {
    let pads = Buffer.alloc((req.at[req.at.length-1] + 1) * 2)
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'keel-controller-tape@1' || tape.target !== req.target || tape.rom !== summary.rom || tape.tickDomain !== 'emulator-render-presentation' || !Number.isSafeInteger(tape.frames) || tape.frames <= req.at[req.at.length-1] || tape.frames > 1000001 || !Array.isArray(tape.inputs)) throw Error('invalid controller tape identity or presentation domain')
      pads = Buffer.alloc(tape.frames * 2); let from = 0, held = 0
      for (const event of tape.inputs) {
        if (!event || Object.keys(event).some(k => k !== 'frame' && k !== 'buttons') || !Number.isSafeInteger(event.frame) || event.frame < from || event.frame >= tape.frames || !Number.isSafeInteger(event.buttons) || event.buttons < 0 || event.buttons > 0x6fe || (event.buttons & ~0x6fe)) throw Error('invalid controller tape input')
        while (from < event.frame) { pads.writeUInt16LE(held, from * 2); from++ }
        held = event.buttons
      }
      while (from < tape.frames) { pads.writeUInt16LE(held, from * 2); from++ }
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-controller-tape'; summary.tapeTickDomain = tape.tickDomain
    }
    const config = join(temp,'config'), data = join(temp,'data')
    mkdirSync(join(config,'flycast'),{recursive:true}); mkdirSync(data)
    writeFileSync(join(config,'flycast','emu.cfg'),'[config]\nrend.vsync = no\nrend.ThreadedRendering = no\nUseReios = yes\nDreamcast.Cable = 3\n')
    process.env.XDG_CONFIG_HOME=config; process.env.XDG_DATA_HOME=data
    process.env.SDL_AUDIODRIVER='dummy'; process.env.LIBGL_ALWAYS_SOFTWARE='1'; process.env.EGL_PLATFORM='surfaceless'
    delete process.env.DISPLAY; delete process.env.WAYLAND_DISPLAY
    process.env.KEEL_FLYCAST_OUT=temp; process.env.KEEL_FLYCAST_FRAMES=req.at.join(',')
    process.env.KEEL_FLYCAST_PADS=join(temp,'pads'); writeFileSync(process.env.KEEL_FLYCAST_PADS,pads)
    summary.tickDomain='emulator-render-presentation'; summary.renderer='flycast-opengl-egl-pbuffer'; summary.boot='flycast-hle-reios'
    args=[req.rom]
  }
  else if (family === 'rpcs3') {
    const localFlash = process.env.KEEL_CAPTURE_RPCS3_FLASH || [join(homedir(), '.keel/testers/rpcs3/dev_flash'), '/root/work/tools/es/rpcs3/home/.config/rpcs3/dev_flash'].find(p => existsSync(join(p,'vsh/module/vsh.self')))
    if (!localFlash) throw Error('owner-local RPCS3 dev_flash is unavailable; set KEEL_CAPTURE_RPCS3_FLASH')
    absolute(localFlash, 'RPCS3 dev_flash')
    childCwd = req.tester + '.resources'
    if (!existsSync(join(childCwd, 'Icons/ui/fade_top.png'))) throw Error('RPCS3 capture resources are unavailable')
    const config = join(temp, 'rpcs3.yml')
    writeFileSync(config, 'Core:\n  PPU Decoder: "Interpreter (static)"\n  SPU Decoder: "Interpreter (static)"\n  RSX FIFO Fetch Accuracy: "Ordered & Atomic"\nVideo:\n  Renderer: OpenGL\n  Shader Mode: "Legacy Recompiler (single-threaded)"\n  Driver Wake-Up Delay: 200\nAudio:\n  Renderer: "Null"\n')
    delete process.env.DISPLAY; delete process.env.WAYLAND_DISPLAY
    process.env.LIBGL_ALWAYS_SOFTWARE = '1'; process.env.EGL_PLATFORM = 'surfaceless'
    process.env.KEEL_RPCS3_OUT = temp; process.env.KEEL_RPCS3_FRAMES = req.at.join(',')
    summary.tickDomain = 'rpcs3-rsx-presentation'; summary.renderer = 'rpcs3-opengl-egl-rsx-texture'
    summary.boot = 'owner-local-dev-flash-readonly'; summary.clock = 'rpcs3-default-host-clock'
    command = '/bin/sh'
    args = [join(dirname(fileURLToPath(import.meta.url)), 'rpcs3-readonly.sh'), localFlash, temp, req.tester, '--headless', '--config', config, req.rom]
  }
  else if (family === 'cemu') {
    mkdirSync(join(temp, 'user'))
    delete process.env.DISPLAY; delete process.env.WAYLAND_DISPLAY
    process.env.LIBGL_ALWAYS_SOFTWARE = '1'; process.env.EGL_PLATFORM = 'surfaceless'
    process.env.KEEL_CEMU_OUTPUT = temp; process.env.KEEL_CEMU_FRAMES = req.at.join(',')
    summary.tickDomain = 'emulator-tv-presentation'; summary.renderer = 'cemu-opengl-egl-latte-texture'
    summary.clock = 'cemu-host-system-time'
    args = [req.rom, join(temp, 'user')]
  }
  else if (family === 'azahar') {
    mkdirSync(join(temp, 'user'))
    delete process.env.DISPLAY; delete process.env.WAYLAND_DISPLAY
    summary.tickDomain = 'emulator-video-frame'; summary.renderer = 'azahar-software-screens'
    summary.screenLayout = 'top-400x240-bottom-320x240-centered'; summary.model = req.target
    process.env.KEEL_AZAHAR_MODEL = req.target
    let pads = Buffer.alloc((req.at[req.at.length-1] + 1) * 2)
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'keel-controller-tape@1' || tape.target !== req.target || tape.rom !== summary.rom || tape.tickDomain !== 'emulator-video-frame' || !Number.isSafeInteger(tape.frames) || tape.frames <= req.at[req.at.length-1] || tape.frames > 1000001 || !Array.isArray(tape.inputs)) throw Error('invalid controller tape identity or frame domain')
      pads = Buffer.alloc(tape.frames * 2); let from = 0, held = 0
      for (const event of tape.inputs) {
        if (!event || Object.keys(event).some(k => k !== 'frame' && k !== 'buttons') || !Number.isSafeInteger(event.frame) || event.frame < from || event.frame >= tape.frames || !Number.isSafeInteger(event.buttons) || event.buttons < 0 || event.buttons > 0xcfff || (event.buttons & ~0xcfff)) throw Error('invalid controller tape input')
        while (from < event.frame) { pads.writeUInt16LE(held, from * 2); from++ }
        held = event.buttons
      }
      while (from < tape.frames) { pads.writeUInt16LE(held, from * 2); from++ }
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-controller-tape'; summary.tapeTickDomain = tape.tickDomain
    }
    process.env.KEEL_AZAHAR_PADS = join(temp, 'pads'); writeFileSync(process.env.KEEL_AZAHAR_PADS, pads)
    args = [req.rom, temp, join(temp,'user')]
  }
  else if (family === 'dolphin') {
    mkdirSync(join(temp, 'user'))
    delete process.env.KEEL_DOLPHIN_PADS
    if (req.tape !== undefined) {
      absolute(req.tape, 'tape')
      const tape = JSON.parse(readFileSync(req.tape, 'utf8'))
      if (tape.schema !== 'keel-controller-tape@1' || tape.target !== req.target || tape.rom !== summary.rom || tape.tickDomain !== 'emulator-video-field' || !Number.isSafeInteger(tape.frames) || tape.frames <= req.at[req.at.length-1] || tape.frames > 1000001 || !Array.isArray(tape.inputs)) throw Error('invalid controller tape identity or field domain')
      const pads = Buffer.alloc(tape.frames * 2); let from = 0, held = 0
      for (const event of tape.inputs) {
        if (!event || Object.keys(event).some(k => k !== 'frame' && k !== 'buttons') || !Number.isSafeInteger(event.frame) || event.frame < from || event.frame >= tape.frames || !Number.isSafeInteger(event.buttons) || event.buttons < 0 || event.buttons > 0x1f7f || (event.buttons & ~0x1f7f)) throw Error('invalid controller tape input')
        while (from < event.frame) { pads.writeUInt16LE(held, from * 2); from++ }
        held = event.buttons
      }
      while (from < tape.frames) { pads.writeUInt16LE(held, from * 2); from++ }
      process.env.KEEL_DOLPHIN_PADS = join(temp, 'pads'); writeFileSync(process.env.KEEL_DOLPHIN_PADS, pads)
      summary.tape = 'sha256:' + hash(req.tape); summary.inputIdentity = 'rom-sha256-and-controller-tape'; summary.tapeTickDomain = tape.tickDomain
    } else {
      process.env.KEEL_DOLPHIN_PADS = join(temp, 'pads')
      writeFileSync(process.env.KEEL_DOLPHIN_PADS, Buffer.alloc((req.at[req.at.length-1] + 1) * 2))
    }
    process.env.KEEL_DOLPHIN_MODEL = req.target
    process.env.KEEL_DOLPHIN_OUT = temp; process.env.KEEL_DOLPHIN_FRAMES = req.at.join(',')
    delete process.env.DISPLAY; delete process.env.WAYLAND_DISPLAY
    summary.tickDomain = 'emulator-video-field'; summary.renderer = 'dolphin-software-xfb'; summary.boot = req.target === 'wii' ? 'dolphin-hle-ios' : 'dolphin-hle-ipl'
    args = ['-u',join(temp,'user'),'-p','headless','-v','Software Renderer','-a','HLE',
      '-C','Dolphin.Core.EmulationSpeed=0','-C','Dolphin.DSP.Backend=No','-C','Dolphin.Core.CPUThread=False',
      '-C','GFX.Hacks.XFBToTextureEnable=False','-C','GFX.Hacks.ImmediateXFBEnable=False','-C','Dolphin.Core.FallbackRegion=1','-e',req.rom]
  }
  else args = [req.rom, temp]
  const childArgs = [...args, ...(['pcsx', 'ppsspp', 'dolphin', 'flycast', 'cemu', 'rpcs3'].includes(family) ? [] : req.at.map(String))]
  const result = t05 ? {status:0} : ['cemu','rpcs3'].includes(family) ? await runOwned(command, childArgs, 120000, 1000, { cwd: childCwd, fatalPattern: family === 'rpcs3' ? 'SIG: Thread terminated due to fatal error' : undefined }) : spawnSync(req.tester, childArgs, { encoding: 'utf8', timeout: 120000, maxBuffer: 1024 * 1024 })
  if (result.error || result.status !== 0) {
    const reason = result.error?.message || result.error || result.stderr || `exit ${result.status}`
    throw Error(`${family} capture failed: ${reason}${result.error && result.stderr ? ': ' + result.stderr.slice(-2000) : ''}`)
  }
  const pending = []; let pixels = 0
  for (const tick of req.at) {
    const item = { tick, path: join(req.output, `frame-${tick}.png`), ...(family === 'pcsx2' ? nativePng(join(temp,`frame-${tick}.png`),req.width||w,req.height||h) : png(join(temp, `frame-${tick}.ppm`), req.width || w, req.height || h)) }
    pixels += item.width * item.height
    if (pixels > 268435456) throw Error('frames exceed the pixel budget')
    pending.push(item)
  }
  const actualW = pending[0].width, actualH = pending[0].height
  summary.width = actualW; summary.height = actualH
  summary.sizeVaries = pending.some(x => x.width !== actualW || x.height !== actualH)
  for (const item of pending) if (existsSync(item.path)) throw Error(`output already exists: ${item.path}`)
  const written = []
  try {
    for (const item of pending) {
      const staged = join(req.output, `.keel-${process.pid}-${item.tick}.tmp`)
      writeFileSync(staged, item.data, { flag: 'wx' }); written.push(staged)
      linkSync(staged, item.path); written.push(item.path); unlinkSync(staged)
    }
  } catch (e) { for (const file of written) rmSync(file, { force: true }); throw e }
  summary.frames = pending.map(({ tick, path, width, height }) => ({ tick, path, width, height, camera: null, objects: [], visibility: 'unknown', errors: [] }))
  summary.ok = true
  }
} catch (e) { summary.errors.push(e.message) }
finally { if (temp) rmSync(temp, { recursive: true, force: true }) }
const summaryFile = resolve(summaryPath), stagedSummary = `${summaryFile}.${randomBytes(16).toString('hex')}.tmp`
let ownsSummaryTemp = false
try {
  const fd = openSync(stagedSummary, 'wx')
  ownsSummaryTemp = true
  try { writeFileSync(fd, JSON.stringify(summary) + '\n') } finally { closeSync(fd) }
  renameSync(stagedSummary, summaryFile)
} catch { if (ownsSummaryTemp) rmSync(stagedSummary, { force: true }); process.exitCode = 2 }
if (!summary.ok) process.exitCode = 1
