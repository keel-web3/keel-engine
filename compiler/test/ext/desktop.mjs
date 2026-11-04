// M19 on the real desktop app (not part of run.mjs: it needs SDL and a window). Build examples/skirmish twice:
//   molten build --target steam-mac --play examples/skirmish/skirmish.mol -o A
//   molten build --target steam-mac --play examples/skirmish/skirmish.mol -o B --ext examples/ext/skirmish_debug
// then `node --no-use-std-math-pow desktop.mjs A/KEEL.app/Contents/MacOS/KEEL B/KEEL.app/Contents/MacOS/KEEL DIR`. It drives
// both through native/platform/desktop/tools/editor_link.mjs: feeds, views, engine commands, and the pixels with every view
// off against the build without the extension. DIR keeps the transcript and the frames.
import { mkdirSync, writeFileSync } from 'node:fs'
import { join, dirname } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const { open } = await import(join(here, '../../../native/platform/desktop/tools/editor_link.mjs'))
const [without, withExt, dir] = process.argv.slice(2)
mkdirSync(dir, { recursive: true })
let passed = 0, failed = 0
const check = (name, ok, why = '') => {
  if (ok) passed += 1
  else failed += 1
  console.log(`${ok ? 'pass' : 'FAIL'}  ${name}${ok ? '' : `\n      ${String(why).slice(0, 500)}`}`)
}
const parse = (l) => { try { return JSON.parse(l.slice(l.indexOf('{'))) } catch { return null } }
const pixels = (f) => f.bytes.subarray(64, 64 + f.width * f.height * 4)
const transcript = []

const a = await open(without, { frames: join(dir, 'without.frame'), args: ['--record'] })
const b = await open(withExt, { frames: join(dir, 'with.frame'), args: ['--record'] })
const say = async (app, line, re) => {
  const r = await app.ask(line, re)
  transcript.push(`> ${line}`, `< ${r}`)
  return r
}
// A play app runs ahead as fast as it can, and g while paused goes back but not on: so play past it, pause, then g.
const hold = async (app, tick) => {
  app.send('p 0')
  for (let f = app.frame(); !(f && f.tick > tick); f = app.frame()) await new Promise((r) => setTimeout(r, 5))
  app.send('p 1')
  await app.go(tick)
}
await hold(a, 60)
await hold(b, 60)
const still = async (app) => { const f0 = app.frame().frame; return app.until(f0 + 2, 60) }
const off0 = await still(a), off1 = await still(b)
check('desktop: at tick 60, paused, with every view off, the app with the extension draws the same pixels as the one without', off0.width === off1.width && Buffer.compare(pixels(off0), pixels(off1)) === 0, `${off0.width}x${off0.height} / ${off1.width}x${off1.height}`)

const feeds = parse(await say(b, 'feed', /^feed \{"frame": \d+, "feeds"/))
check('desktop: feed lists the three feeds, off', feeds?.feeds?.map((f) => `${f.name}:${f.on}`).join() === 'units:false,unit-count:false,tower-shots:false', JSON.stringify(feeds))
const none = await say(a, 'feed', /^Refused feed/)
check('desktop: the build without an extension refuses feed and says why', /no editor extension/.test(none), none)
b.send('p 0')
const on = parse(await say(b, 'feed on units', /^feed \{"frame": \d+, "name": "units", "on"/))
const sample = async (n) => {
  for (const end = Date.now() + 20000; Date.now() < end; await new Promise((r) => setTimeout(r, 5))) {
    const got = b.lines.filter((l) => l.startsWith('feed {"name": "units"'))
    if (got.length >= n) return got[n - 1]
  }
  return null
}
const s1 = parse(await sample(1))
const s2 = parse(await sample(2))
transcript.push(`< ${JSON.stringify(s1)}`, `< ${JSON.stringify(s2)}`)
check('desktop: feed on units, then a sample every 10 frames with each unit\'s hp, x and y', on?.on === true && s1?.rows?.length === 2 && s2.frame - s1.frame === 10 && s2.tick > s1.tick && s1.rows[0].id === 'Unit#1' && typeof s1.rows[0].hp === 'number', JSON.stringify([on, s1, s2]))
await say(b, 'feed off units', /^feed \{"frame": \d+, "name": "units", "on": false/)
await hold(b, 60)

const viewOn = parse(await say(b, 'view on units', /^view \{"frame": \d+, "name": "units"/))
check('desktop: view on units draws, through the camera the picture is drawn from', viewOn?.on === true && viewOn.drawn?.pixels > 0 && ['game', 'app', 'editor'].includes(viewOn.through), JSON.stringify(viewOn))
const shown = await still(b)
const changed = (() => { let n = 0; const p0 = pixels(off0), p1 = pixels(shown); for (let i = 0; i < p0.length; i += 4) if (p0[i] !== p1[i] || p0[i + 1] !== p1[i + 1] || p0[i + 2] !== p1[i + 2]) n += 1; return n })()
check('desktop: with the view on, pixels change', changed > 0, changed)
writeFileSync(join(dir, 'view-on.frame'), shown.bytes)
await say(b, 'view off units', /^view \{"frame": \d+, "name": "units", "on": false/)
const back = await still(b)
check('desktop: view off, and the pixels are the build without the extension\'s again', Buffer.compare(pixels(back), pixels(off0)) === 0)

const eng = async (run, command, args) => parse(await say(b, `engine ${JSON.stringify({ command, run, args })}`, new RegExp(`^engine \\{"frame": \\d+, "run": ${run},`)))
const r1 = await eng(1, 'engine.skirmish.speed', { speed: 0.5 })
check('desktop: engine.skirmish.speed runs v skirmish.SPEED 0.5', r1?.ok === true && r1.result.ran[0].line === 'v skirmish.SPEED 0.5' && /^Tuned/.test(r1.result.ran[0].said), JSON.stringify(r1))
const r2 = await eng(2, 'engine.skirmish.speed', { speed: 9 })
check('desktop: past its max it is bad_args, nothing run', r2?.ok === false && r2.code === 'bad_args' && r2.field === 'args.speed', JSON.stringify(r2))
const r3 = await eng(3, 'engine.skirmish.focus', { id: 'Unit#1' })
check('desktop: engine.skirmish.focus selects and frames Unit#1', r3?.ok === true && r3.result.ran.map((r) => r.line).join('|') === 'sel Unit#1|cam frame Unit#1', JSON.stringify(r3))
const r4 = await eng(4, 'engine.skirmish.focus', { id: 'Unit#1\nseed 9' })
check('desktop: an id carrying a line is refused', r4?.ok === false && r4.field === 'args.id', JSON.stringify(r4))
const r5 = await eng(5, 'engine.skirmish.debug', { on: true })
check('desktop: engine.skirmish.debug turns the view and the feed on', r5?.ok === true && r5.result.ran.map((r) => r.line).join('|') === 'view on units|feed on units', JSON.stringify(r5))
const r6 = await eng(6, 'engine.skirmish.reseed', { seed: 7 })
check('desktop: engine.skirmish.reseed seeds the scene', r6?.ok === true && /^Seeded 7/.test(r6.result.ran[0].said), JSON.stringify(r6))
const r7 = parse(await say(a, `engine ${JSON.stringify({ command: 'engine.skirmish.speed', run: 7, args: { speed: 0.5 } })}`, /^engine /))
check('desktop: the build without the extension answers engine with ok false and why', r7?.ok === false && /no editor extension/.test(r7.error), JSON.stringify(r7))

await a.close()
await b.close()
writeFileSync(join(dir, 'transcript.txt'), transcript.join('\n') + '\n')
console.log(`${passed} passed, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
