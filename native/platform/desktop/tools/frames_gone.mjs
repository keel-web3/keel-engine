// The frame file goes while a desktop play app runs, as the editor's Play does it: deleted, or cut back to 64 zero bytes (a
// new Play writing its header over the same name), with the link still open, and once more with the cut and the link closed
// together. Each time the app must stop by itself, exit 0, say why on stderr, write "quitBy": "frame file gone" (or "editor
// closed" when the link closed first) in last-run.json, and leave no crash report (KEEL* in ~/Library/Logs/DiagnosticReports
// or /Library/Logs/DiagnosticReports newer than the run's start). Needs a Mac with a GPU and a --play app built:
//   node frames_gone.mjs APP_DIR/KEEL.app/Contents/MacOS/KEEL OUT_DIR
// Prints one line a check and `passed N failed M`; exits 1 on a failure.
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { join, resolve } from 'node:path'
import { open } from './editor_link.mjs'

const [exe, out] = process.argv.slice(2).map((p) => resolve(p))
if (!exe || !out) {
  console.error('usage: node frames_gone.mjs EXE OUT_DIR')
  process.exit(2)
}
mkdirSync(out, { recursive: true })
let passed = 0, failed = 0
const check = (name, ok, detail = '') => {
  ok ? passed++ : failed++
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${ok || !detail ? '' : `: ${String(detail).slice(0, 900)}`}`)
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
// A user's app crashing writes its report to ~/Library/Logs/DiagnosticReports; one started over ssh, to /Library's.
const reports = [join(homedir(), 'Library/Logs/DiagnosticReports'), '/Library/Logs/DiagnosticReports']
const crashes = (since) => reports.flatMap((d) => (existsSync(d) ? readdirSync(d) : []).filter((f) => f.startsWith('KEEL') && statSync(join(d, f)).mtimeMs >= since).map((f) => join(d, f)))
const exited = (child, wait) => new Promise((done) => {
  if (child.exitCode !== null || child.signalCode !== null) return done({ code: child.exitCode, signal: child.signalCode })
  const t = setTimeout(() => done(null), wait)
  child.once('exit', (code, signal) => { clearTimeout(t); done({ code, signal }) })
})

const started = Date.now() - 1000
const cases = [
  ['deleted', (f) => unlinkSync(f), /the frame file .* was deleted: the editor is done with this run, so it stops/, 'frame file gone'],
  ['cut to 64 bytes', (f) => writeFileSync(f, Buffer.alloc(64)), /the frame file .* was cut to 64 bytes, short of a frame's \d+: the editor is done with this run, so it stops|the frame file .* was cut short while a frame was written/, 'frame file gone'],
  ['cut and the link closed at once', (f, app) => { writeFileSync(f, Buffer.alloc(64)); app.child.stdin.end() }, null, null],
]
for (const [name, gone, said, quit] of cases) {
  const dir = join(out, name.replace(/\W+/g, '-'))
  rmSync(dir, { recursive: true, force: true })
  mkdirSync(dir, { recursive: true })
  const frames = join(dir, 'frames.bin')
  const app = await open(exe, { frames, env: { KEEL_OUT: dir } })
  const before = app.frame().frame
  await app.until(before + 5)  // Playing: frames keep coming.
  gone(frames, app)
  const end = await exited(app.child, 15000)
  if (end === null) app.child.kill()
  const log = (() => { try { return JSON.parse(readFileSync(join(dir, 'last-run.json'), 'utf8')) } catch { return null } })()
  const err = app.stderr()
  check(`${name}: the app stops by itself, exit 0, no signal`, end?.code === 0 && end.signal === null, JSON.stringify({ end, err: err.slice(-600) }))
  if (said) check(`${name}: it says why on stderr`, said.test(err), err.slice(-600))
  check(`${name}: last-run.json says what stopped it`, quit ? log?.quitBy === quit : log?.quitBy === 'frame file gone' || log?.quitBy === 'editor closed', JSON.stringify(log?.quitBy ?? log))
  writeFileSync(join(dir, 'stderr.txt'), err)
}
await sleep(3000)  // ReportCrash writes a report a moment after the crash.
const made = crashes(started)
check('no crash report (KEEL* in either DiagnosticReports) since the first run started', made.length === 0, made.join(', '))
console.log(`passed ${passed} failed ${failed}`)
process.exit(failed === 0 ? 0 : 1)
