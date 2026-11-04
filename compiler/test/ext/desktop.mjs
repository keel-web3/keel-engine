// M19 on the real desktop app (not part of run.mjs: it needs SDL and a window). Build examples/skirmish twice, and the
// marks test game once:
//   molten build --target steam-mac --play examples/skirmish/skirmish.mol -o A
//   molten build --target steam-mac --play examples/skirmish/skirmish.mol -o B --ext examples/ext/skirmish_debug
//   molten build --target steam-mac --play test/ext/marks/marks.mol -o M
// then, from compiler/, `node --no-use-std-math-pow test/ext/desktop.mjs A/KEEL.app/Contents/MacOS/KEEL
// B/KEEL.app/Contents/MacOS/KEEL M/KEEL.app/Contents/MacOS/KEEL DIR`. It drives them through
// native/platform/desktop/tools/editor_link.mjs: feeds, views, engine commands, pixels with every view off against the build
// without the extension, the same extension loaded live into A against B, unload, and a view's box over what the app draws
// at its row's spot on a level. DIR keeps the transcript and the frames.
import { mkdirSync, writeFileSync } from 'node:fs'
import { join, dirname } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const { open } = await import(join(here, '../../../native/platform/desktop/tools/editor_link.mjs'))
const [without, withExt, marksApp, dir] = process.argv.slice(2)
const example = join(here, '../../examples/ext/skirmish_debug')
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
const still = async (app) => { const f = app.frame(); return app.until(f.frame + 2, f.tick) }
const off0 = await still(a), off1 = await still(b)
check('desktop: at tick 60, paused, with every view off, the app with the extension draws the same pixels as the one without', off0.width === off1.width && Buffer.compare(pixels(off0), pixels(off1)) === 0, `${off0.width}x${off0.height} / ${off1.width}x${off1.height}`)

const feeds = parse(await say(b, 'feed', /^feed \{"frame": \d+, "feeds"/))
check('desktop: feed lists the three feeds, off', feeds?.feeds?.map((f) => `${f.name}:${f.on}`).join() === 'units:false,unit-count:false,tower-shots:false', JSON.stringify(feeds))
const none = parse(await say(a, 'feed', /^feed \{"frame"/))
check('desktop: the build without --ext has no feeds until one is loaded', none?.feeds?.length === 0, JSON.stringify(none))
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

const r7 = parse(await say(a, `engine ${JSON.stringify({ command: 'engine.skirmish.speed', run: 7, args: { speed: 0.5 } })}`, /^engine /))
check('desktop: the build without the extension answers engine with no_command until it loads one', r7?.ok === false && r7.code === 'no_command', JSON.stringify(r7))

// Live: the same extension loaded into the app built without it draws what the one built with it draws, and feeds the
// same rows. Both are held at tick 60 with the units view on; then unload gives back the picture from before.
await hold(b, 60)
await say(b, 'view on units', /^view \{"frame": \d+, "name": "units", "on": true/)
const bakedOn = await still(b)
await hold(a, 60)
const loaded = parse(await say(a, `ext load ${example}`, /^(ext \{|Refused ext)/))
check('desktop: ext load loads the example live, no rebuild', loaded?.loaded === true && loaded.name === 'keel.skirmish-debug' && loaded.views.join() === 'units,grid', JSON.stringify(loaded))
await say(a, 'view on units', /^view \{"frame": \d+, "name": "units", "on": true/)
const liveOn = await still(a)
check('desktop: live, the view draws exactly what the extension built in draws', Buffer.compare(pixels(liveOn), pixels(bakedOn)) === 0)
writeFileSync(join(dir, 'live-view-on.frame'), liveOn.bytes)
const rowsAt = async (app) => {
  const from = app.lines.length
  await say(app, 'feed on units', /^feed \{"frame": \d+, "name": "units", "on": true/)
  for (const end = Date.now() + 20000; Date.now() < end; await new Promise((r) => setTimeout(r, 5))) {
    const got = app.lines.slice(from).find((l) => l.startsWith('feed {"name": "units"'))
    if (got) {
      await say(app, 'feed off units', /^feed \{"frame": \d+, "name": "units", "on": false/)
      return parse(got)
    }
  }
  return null
}
const liveRows = await rowsAt(a), bakedRows = await rowsAt(b)
check('desktop: live, the feed gives the same rows at the same tick as built in', liveRows?.tick === 60 && JSON.stringify(liveRows.rows) === JSON.stringify(bakedRows?.rows), JSON.stringify([liveRows, bakedRows]))
// Unit 2 at tick 60: the level is 64 by 48, and Unit 2 walks from x 56 at a quarter a tick, so it's past the edge. The game
// draws no units of its own; objects still exposes the row's position, where its debug box goes, off the map.
const unit2 = liveRows?.rows?.find((r) => r.id === 'Unit#2')
check('desktop: Unit#2 is at x 71 at tick 60, past the level\'s 64: off the map, where its box is drawn', unit2?.x === 71 && unit2.y === 40, JSON.stringify(unit2))
const objects = parse(await say(a, 'objects', /^objects /))
check('desktop: objects gives Unit#2 the position reported by its feed', JSON.stringify(objects?.objects?.find((o) => o.id === 'Unit#2')?.pos) === JSON.stringify([unit2?.x, unit2?.y, 0]), JSON.stringify(objects?.objects?.find((o) => o.id === 'Unit#2'))?.slice(0, 200))
const gone = parse(await say(a, 'ext unload keel.skirmish-debug', /^(ext \{|Refused ext)/))
const after = await still(a)
check('desktop: ext unload, and the pixels are the ones before it loaded', gone?.unloaded === true && Buffer.compare(pixels(after), pixels(off0)) === 0, JSON.stringify(gone))
const refusedLoad = await say(a, `ext load ${join(here, 'marks/ext')}`, /^(ext \{|Refused ext)/)
check('desktop: a manifest for another game is refused live as molten refuses it (MOL1103)', /^Refused ext load .*: MOL1103 at engine\.feeds\[0\]\.column\.kind, line \d+: /.test(refusedLoad), refusedLoad)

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
await a.close()
await b.close()

// A view's box over a crate sits over what the app draws on that spot of the level: a shape placed with the crate.
const m = await open(marksApp, { frames: join(dir, 'marks.frame'), args: ['--record'] })
await hold(m, 30)
const plainM = await still(m)
const lm = parse(await say(m, `ext load ${join(here, 'marks/ext')}`, /^(ext \{|Refused ext)/))
await say(m, 'view on crates', /^view \{"frame": \d+, "name": "crates", "on": true/)
const boxed = await still(m)
writeFileSync(join(dir, 'marks-view-on.frame'), boxed.bytes)
let x0 = 1e9, y0 = 1e9, x1 = -1, y1 = -1
for (let y = 0; y < boxed.height; y += 1) {
  for (let x = 0; x < boxed.width; x += 1) {
    if (boxed.px(x, y) !== plainM.px(x, y)) x0 = Math.min(x0, x), y0 = Math.min(y0, y), x1 = Math.max(x1, x), y1 = Math.max(y1, y)
  }
}
const cx = Math.round((x0 + x1) / 2), cy = Math.round((y0 + y1) / 2)
check('desktop: the crate\'s box is drawn', lm?.loaded === true && x1 >= 0, JSON.stringify([lm, x0, y0, x1, y1]))
await say(m, 'view off crates', /^view \{"frame": \d+, "name": "crates", "on": false/)
await still(m)
const pick = parse(await say(m, `? ${cx} ${cy}`, /^at /))
check('desktop: `?` at the middle of the crate\'s box picks the shape placed on the crate\'s spot', pick?.object === 'shape#post' && pick.table === 'shape' && pick.row === 0, JSON.stringify(pick)?.slice(0, 300))
await m.close()
writeFileSync(join(dir, 'transcript.txt'), transcript.join('\n') + '\n')
console.log(`${passed} passed, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
