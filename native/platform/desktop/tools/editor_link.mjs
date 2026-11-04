// Drives a desktop app on the editor link, as the KEEL editor's Play does, with no editor: for checks and timings.
//   import { open } from './editor_link.mjs'
//   const app = await open(EXE, { frames: FILE, env: { KEEL_EDITOR_CLASS: 'tiles-8' }, args: ['--class', 'tiles-8'] })
//   await app.go(600)          `g 600`, then waits until a frame shows tick 600; gives the milliseconds it took. A play build
//                              starts with recording off, so only g 0 and where it is are reached: it throws with the app's
//                              "Couldn't go to tick" line then. args: ['--record'] (or `record on`) keeps a tape to go along
//   await app.ask('d', /^tick /)  sends a line and waits for the first reply line it matches
//   app.frame()                the frame file's header and a pixel reader: { frame, width, height, tick, length, px(x, y) }
//   await app.close()
// EXE is the app's binary (KEEL.app/Contents/MacOS/KEEL). Run as `node editor_link.mjs EXE LINE...` it sends each line, waits
// a frame after each, and prints what came back. KEEL_EDITOR_FRAMES names the frame file.
import { spawn } from 'node:child_process'
import { existsSync, readFileSync, rmSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

export async function open(exe, { frames, env = {}, args = [], timeout = 60000 } = {}) {
  rmSync(frames, { force: true })  // A frame file left from another run would read as this one's.
  const child = spawn(exe, args, { env: { ...process.env, KEEL_EDITOR_FRAMES: frames, ...env }, stdio: ['pipe', 'pipe', 'pipe'] })
  const lines = []
  const waiting = []
  let buffer = ''
  let err = ''
  child.stdout.on('data', (d) => {
    buffer += d
    for (let i; (i = buffer.indexOf('\n')) >= 0;) {
      const line = buffer.slice(0, i)
      buffer = buffer.slice(i + 1)
      lines.push(line)
      for (const w of [...waiting]) if (w.re.test(line)) waiting.splice(waiting.indexOf(w), 1), w.done(line)
    }
  })
  child.stderr.on('data', (d) => { err += d })
  const frame = () => {
    if (!existsSync(frames)) return null
    const b = readFileSync(frames)
    if (b.length < 64) return null
    const width = b.readUInt32LE(4), height = b.readUInt32LE(8)
    return {
      frame: b.readUInt32LE(0), width, height, tick: b.readUInt32LE(12), length: b.readUInt32LE(16),
      px: (x, y) => { const i = 64 + (y * width + x) * 4; return (b[i + 2] << 16) | (b[i + 1] << 8) | b[i] },
      bytes: b,
    }
  }
  const send = (line) => child.stdin.write(line + '\n')
  /** Sends a line and waits for a reply matching `re`, from what's come back since it was sent. */
  const ask = (line, re, wait = timeout) => {
    const from = lines.length
    const p = new Promise((resolve, reject) => {
      const t = setTimeout(() => reject(new Error(`no reply to ${line} matching ${re} in ${wait} ms: ${lines.slice(from).join(' | ')} ${err.slice(-400)}`)), wait)
      waiting.push({ re, done: (l) => { clearTimeout(t); resolve(l) } })
    })
    send(line)
    return p
  }
  /** Waits until the frame file has a frame past `after` that shows `tick`, or any frame past `after` when tick is null. */
  const until = async (after, tick = null, wait = timeout) => {
    const end = Date.now() + wait
    for (;;) {
      const f = frame()
      if (f && f.frame > after && (tick === null || f.tick === tick)) return f
      if (Date.now() > end) throw new Error(`no frame past ${after}${tick === null ? '' : ` at tick ${tick}`} in ${wait} ms (last: ${f ? `${f.frame} at ${f.tick}` : 'none'}) ${err.slice(-400)}`)
      await sleep(1)
    }
  }
  const go = async (tick) => {
    const before = frame()?.frame ?? 0
    const start = performance.now()
    const from = lines.length
    send(`g ${tick}`)
    const end = Date.now() + timeout
    for (;;) {
      const f = frame()
      if (f && f.frame > before && f.tick === tick) break
      const refused = lines.slice(from).find((l) => l.startsWith(`Couldn't go to tick ${tick}:`) || l.startsWith(`Refused g ${tick}:`))
      if (refused) throw new Error(refused)
      if (Date.now() > end) throw new Error(`no frame past ${before} at tick ${tick} in ${timeout} ms (last: ${f ? `${f.frame} at ${f.tick}` : 'none'}) ${err.slice(-400)}`)
      await sleep(1)
    }
    return performance.now() - start
  }
  // Ready once it has written a frame.
  await until(0)
  return {
    child, lines, send, ask, until, go, frame,
    stderr: () => err,
    close: async () => { child.stdin.end(); for (let i = 0; i < 300 && child.exitCode === null; i += 1) await sleep(10); if (child.exitCode === null) child.kill() },
  }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [exe, ...script] = process.argv.slice(2)
  if (!exe || !process.env.KEEL_EDITOR_FRAMES) {
    console.error('usage: KEEL_EDITOR_FRAMES=FILE node editor_link.mjs EXE LINE...')
    process.exit(2)
  }
  const app = await open(exe, { frames: process.env.KEEL_EDITOR_FRAMES })
  for (const line of script) {
    const before = app.frame().frame
    app.send(line)
    await app.until(before + 1)
  }
  await sleep(100)
  console.log(app.lines.join('\n'))
  await app.close()
}
