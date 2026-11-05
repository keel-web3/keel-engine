// A level's catalog generators in the real desktop app: a steam-mac --play build of field.mol (terrain's marsh relief, holly
// scattered over "wood", bridges over "creek", 32 x 24 at scene seed 5), driven on the editor link as the editor drives it.
// Needs a Mac with a GPU and the app built (yuna):
//   KEEL_CATALOG=ENGINE/catalog/catalog.json molten build --target steam-mac --play field.mol -o APP_DIR
//   node desktop.mjs APP_DIR/KEEL.app/Contents/MacOS/KEEL MOLTEN_BIN GAME_DIR OUT_DIR
// GAME_DIR holds field.mol and field.level.json (edited here, and put back). It checks the generators' pixels, `objects`,
// `? X Y` on a plant and a span, `sel`, `cam frame`, a re-roll, a lock, and a live `level FILE`, and writes PNGs of the frames
// to OUT_DIR. Prints one line a check and `passed N failed M`.
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { deflateSync } from 'node:zlib'
import { open } from '../../../native/platform/desktop/tools/editor_link.mjs'

const [exe, molten, game, out] = process.argv.slice(2).map((p) => resolve(p))
mkdirSync(out, { recursive: true })
let passed = 0, failed = 0
const check = (name, ok, detail = '') => {
  ok ? passed++ : failed++
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${ok || !detail ? '' : `: ${String(detail).slice(0, 900)}`}`)
}
const level = join(game, 'field.level.json')
const canon = readFileSync(level, 'utf8')
const edit = (...words) => JSON.parse(spawnSync(molten, ['level', 'edit', level, ...words, '--entry', join(game, 'field.mol'), '--json'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout)

// The plain app's camera over the level (LevelShapes::overview of 32 x 24), to say which pixel a spot lands on in 1280 x 720.
const W = 1280, H = 720
const view = (() => {
  const fov = 60, span = 32, dist = span * 0.75 / Math.tan(fov * Math.PI / 360), pitch = 50 * Math.PI / 180
  const target = [16, 0, 12], eye = [16, dist * Math.sin(pitch), 12 + dist * Math.cos(pitch)]
  const sub = (a, b) => a.map((v, i) => v - b[i]), dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
  const norm = (a) => { const l = Math.hypot(...a); return a.map((v) => v / l) }
  const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
  const forward = norm(sub(target, eye)), right = norm(cross(forward, [0, 1, 0])), up = cross(right, forward), tan = Math.tan(fov * Math.PI / 360)
  return (p) => {
    const d = sub(p, eye), z = dot(d, forward)
    return [Math.round(W / 2 + dot(d, right) / (z * tan * (W / H)) * (W / 2)), Math.round(H / 2 - dot(d, up) / (z * tan) * (H / 2))]
  }
})()

function png(f, file) {
  const raw = Buffer.alloc((f.width * 3 + 1) * f.height)
  for (let y = 0; y < f.height; y += 1) {
    for (let x = 0; x < f.width; x += 1) {
      const c = f.px(x, y), o = y * (f.width * 3 + 1) + 1 + x * 3
      raw[o] = (c >> 16) & 255, raw[o + 1] = (c >> 8) & 255, raw[o + 2] = c & 255
    }
  }
  const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
  const crc = (b) => { let c = 0xffffffff; for (const v of b) c = crcTable[(c ^ v) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0 }
  const chunk = (type, data) => { const len = Buffer.alloc(4); len.writeUInt32BE(data.length); const td = Buffer.concat([Buffer.from(type), data]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([len, td, c]) }
  const head = Buffer.alloc(13); head.writeUInt32BE(f.width, 0); head.writeUInt32BE(f.height, 4); head[8] = 8; head[9] = 2
  writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]))
}
// A frame's pixels over the level, as one string: two frames are the same picture when these are equal. The plain app's clear
// shade drifts with time, so a pixel of the corner's shade (past the level's edge) counts as `_`, whatever the shade is.
const picture = (f) => {
  const clear = f.px(4, 4)
  let s = ''
  for (let y = 0; y < f.height; y += 4) for (let x = 0; x < f.width; x += 4) { const c = f.px(x, y); s += (c === clear ? '_' : c.toString(36)) + ',' }
  return s
}
const at = (line) => JSON.parse(line.replace(/^at \d+ \d+ /, ''))

const app = await open(exe, { frames: join(out, 'frames.bin'), timeout: 60000 })
try {
  const fresh = async () => app.until(app.frame()?.frame ?? 0)
  let f = await app.until(0)
  f = await app.until(f.frame + 2)
  png(f, join(out, 'start.png'))
  const start = picture(f)
  // The top corner is past the level's far edge, the plain shade; the level's middle is ground or water.
  check('a frame shows the generators over the level: the middle is drawn, not the plain shade', f.px(...view([16, 0, 12])) !== f.px(4, 4), JSON.stringify({ mid: f.px(...view([16, 0, 12])), corner: f.px(4, 4) }))
  const objects = JSON.parse((await app.ask('objects', /^objects /)).slice(8))
  const gens = objects.objects.filter((o) => o.kind === 'gen')
  check('objects lists gen:terrain (origin terrain, in the level\'s "terrain"), gen:creek_bridges and gen:holly_wood (origin generator, in "gens")', JSON.stringify(gens.map((o) => o.id)) === '["gen:terrain","gen:creek_bridges","gen:holly_wood"]' &&
    gens.every((o) => Object.values(o.values).every((v) => (o.id === 'gen:terrain' ? v.origin === 'terrain' && v.in === 'terrain' : v.origin === 'generator' && v.in === 'gens') && v.seed === 5)), JSON.stringify(gens.map((o) => [o.id, o.values?.gen])))
  // A plant: the first pixel over the wood that a pick says is holly.
  let plant = null
  for (let z = 2; z <= 11 && !plant; z += 1.5) {
    for (let x = 2; x <= 13 && !plant; x += 1.5) {
      const p = view([x, 0.6, z])
      const a = at(await app.ask(`? ${p[0]} ${p[1]}`, /^at /))
      if (a.object === 'gen:holly_wood') plant = { p, a }
    }
  }
  check('? X Y on a plant says gen:holly_wood, its row and which plant', plant !== null && plant.a.table === 'gen' && plant.a.row === 2 && Number.isInteger(plant.a.instance), JSON.stringify(plant))
  const ground = at(await app.ask(`? ${view([20, -0.3, 22]).join(' ')}`, /^at /))
  check('and on the ground or water, gen:terrain, from the level\'s "terrain"', ground.object === 'gen:terrain' && ground.row === 0 && ground.origin === 'terrain' && ground.in === 'terrain', JSON.stringify(ground))
  const editOn = await app.ask('edit on', /^edit /)
  check('edit on draws from the editor camera', /"camera": "editor"/.test(editOn), editOn)
  const sel = JSON.parse((await app.ask('sel gen:holly_wood', /^sel /)).slice(4))
  check('sel gen:holly_wood outlines its plants', sel.outlined > 50 && sel.object?.id === 'gen:holly_wood', JSON.stringify(sel).slice(0, 300))
  f = await fresh()
  png(f, join(out, 'sel.png'))
  const framed = await app.ask('cam frame gen:creek_bridges', /^cam /)
  const cam = JSON.parse(framed.slice(4))
  check('cam frame gen:creek_bridges frames its spans\' triangles, in the creek', cam.from === 'triangles' && cam.box?.min[0] >= 15.5 && cam.box?.max[0] <= 32.5 && cam.distance > 0.5 && cam.distance < 60, framed)
  f = await fresh()
  f = await app.until(f.frame + 2)
  png(f, join(out, 'framed.png'))
  const span = at(await app.ask('? 640 360', /^at /))
  check('and the frame shows a span in the middle: ? there says gen:creek_bridges', span.object === 'gen:creek_bridges' && span.row === 1 && Number.isInteger(span.instance), JSON.stringify(span))
  // The selection's ring stays on while the game plays, so it goes first: the pictures below are the generators' own.
  await app.ask('sel', /^sel /)
  await app.ask('edit off', /^edit /)
  // The picture to come back to: after edit off, at seed 5.
  f = await fresh()
  f = await app.until(f.frame + 2)
  const base = picture(f)
  png(f, join(out, 'base.png'))
  check('edit off: the level\'s own camera again, the same picture as at the start', base === start)
  const diff = (a, b) => { const x = a.split(','), y = b.split(','); let n = 0; for (let i = 0; i < x.length; i++) if (x[i] !== y[i]) n++; return `${n} of ${x.length} samples differ` }
  // Re-roll: another scene seed, then 5 again.
  const nine = await app.ask('seed 9', /^Seeded/)
  f = await fresh()
  f = await app.until(f.frame + 2)
  png(f, join(out, 'seed9.png'))
  const rolled = picture(f)
  check('seed 9 draws every generator again from it: another picture', /^Seeded 9/.test(nine) && rolled !== base, nine)
  await app.ask('seed 5', /^Seeded/)
  f = await fresh()
  f = await app.until(f.frame + 2)
  png(f, join(out, 'seed5.png'))
  check('seed 5 draws the same picture again, pixel for pixel', picture(f) === base, diff(picture(f), base))
  // A lock and a static burn keep what they draw across a re-roll, sent live.
  const locks = [edit('lock', 'gen:holly_wood'), edit('lock', 'gen:terrain'), edit('burn', 'gen:creek_bridges', 'static')]
  const took = await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  await app.ask('seed 9', /^Seeded/)
  f = await fresh()
  f = await app.until(f.frame + 2)
  png(f, join(out, 'locked9.png'))
  check('locked and burned, seed 9 draws seed 5\'s picture: they keep their seeds', locks.every((l) => l.ok) && /^Took/.test(took) && picture(f) === base, diff(picture(f), base) + ' ' + took + JSON.stringify(locks.map((l) => l.ok)))
  const objs2 = JSON.parse((await app.ask('objects', /^objects /)).slice(8)).objects
  check('and objects says locked and burned', objs2.find((o) => o.id === 'gen:holly_wood')?.values?.gen?.origin === 'locked' && objs2.find((o) => o.id === 'gen:creek_bridges')?.values?.gen?.origin === 'burned', JSON.stringify(objs2.filter((o) => o.kind === 'gen').map((o) => o.values.gen)))
  // Live: a new holly seed after `level FILE`.
  writeFileSync(level, canon)
  edit(JSON.stringify({ op: 'set-field', id: 'holly_wood', field: 'seed', value: 8 }))
  await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  await app.ask('seed 5', /^Seeded/)
  f = await fresh()
  f = await app.until(f.frame + 2)
  png(f, join(out, 'live.png'))
  check('a changed seed sent live with `level FILE` draws the holly again: another picture', picture(f) !== base)
  const d = await app.ask('d', /^tick /)
  check('the digest is the game\'s own: generators are drawn, not played', /"digest"/.test(d), d)
  writeFileSync(join(out, 'digest.txt'), d + '\n')
} catch (e) {
  check('the app answered', false, e.stack)
} finally {
  await app.close()
  writeFileSync(level, canon)
}
console.log(`passed ${passed} failed ${failed}`)
process.exit(failed ? 1 : 0)
