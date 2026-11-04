// Level transforms in the real desktop app: a steam-mac --play build of desk/plank.mol (a plank turned 90 degrees and
// stretched 1.5 along its length, and a knob parented to it), driven on the editor link as the editor drives it. Needs a
// Mac with a GPU and the app built (yuna):
//   molten build --target steam-mac --play desk/plank.mol -o APP_DIR
//   node desktop.mjs APP_DIR/KEEL.app/Contents/MacOS/KEEL MOLTEN_BIN GAME_DIR OUT_DIR
// GAME_DIR holds plank.mol and plank.level.json (edited here, and put back). It checks the pixels where the plain app's
// camera over the level puts the turned and stretched plank (and where it would be unturned), the knob at its composed
// spot, `objects`, `? X Y`, `sel`, `cam frame`, and a rot taken away live with `level FILE`, and writes PNGs of the frames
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
const level = join(game, 'plank.level.json')
const canon = readFileSync(level, 'utf8')
const edit = (op) => JSON.parse(spawnSync(molten, ['level', 'edit', level, JSON.stringify(op), '--entry', join(game, 'plank.mol'), '--json'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout)

// The plain app's camera over the level (LevelShapes::overview), as shapes/desktop.mjs has it: which pixel a spot lands on.
const W = 1280, H = 720
const view = (() => {
  const fov = 60, span = 16, dist = span * 0.75 / Math.tan(fov * Math.PI / 360), pitch = 50 * Math.PI / 180
  const target = [8, 0, 8], eye = [8, dist * Math.sin(pitch), 8 + dist * Math.cos(pitch)]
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

const app = await open(exe, { frames: join(out, 'frames.bin'), timeout: 30000 })
const pick = async (p) => JSON.parse((await app.ask(`? ${view(p).join(' ')}`, /^at /)).replace(/^at \d+ \d+ /, ''))
const objectsNow = async () => Object.fromEntries(JSON.parse((await app.ask('objects', /^objects /)).slice(8)).objects.map((o) => [o.id, o]))
try {
  const fresh = async () => app.until(app.frame()?.frame ?? 0)
  let f = await app.until(0)
  f = await app.until(f.frame + 2)
  png(f, join(out, 'start.png'))
  const bg = f.px(4, 4)
  // Turned 90, the plank's 6 along x lies along the map's y, stretched to 9: z 3.5 to 12.5 at x 8. Unturned it would
  // cover x 3.5 to 12.5 at z 8, so x 11 there is the shade. The knob, at [0, 2] from it, is at [6, 8].
  const ends = [view([8, 0, 4]), view([8, 0, 12])], unturned = view([11, 0, 8]), knob = view([6, 0, 8])
  check('the plank is drawn turned and stretched: both its far ends show, and where unturned it would be is the shade', ends.every((p) => f.px(...p) !== bg) && f.px(...unturned) === bg, JSON.stringify({ bg, ends: ends.map((p) => f.px(...p)), unturned: f.px(...unturned) }))
  check('the knob is drawn at its composed spot, [6, 8]', f.px(...knob) !== bg, JSON.stringify({ bg, knob: f.px(...knob) }))
  const objects = await objectsNow()
  const plank = objects['shape#plank'], knobObj = objects['shape#knob']
  check('objects reports the plank\'s rot and scale, with set paths, and its world transform', JSON.stringify(plank?.rot) === '[90,0,0]' && JSON.stringify(plank?.scale) === '[1.5,1,1]' && plank?.values?.rot?.set === 'rot' && plank?.values?.scale?.set === 'scale' && JSON.stringify(plank?.transform?.world) === '{"at":[8,8],"rot":[90,0,0],"scale":[1.5,1,1]}', JSON.stringify(plank))
  check('and the knob\'s parent, its local at and its world spot', JSON.stringify(knobObj?.pos) === '[6,0,8]' && knobObj?.transform?.parent?.value === 'shape#plank' && knobObj?.values?.parent?.set === 'parent' && JSON.stringify(knobObj?.values?.at?.value) === '[0,2]' && JSON.stringify(knobObj?.transform?.world?.at) === '[6,8]', JSON.stringify(knobObj))
  const atEnd = await pick([8, 0, 12]), atKnob = await pick([6, 0, 8]), atUnturned = await pick([11, 0, 8])
  check('? X Y on the plank\'s stretched end says shape#plank, on the knob shape#knob, and where unturned it would be, nothing', atEnd.object === 'shape#plank' && atKnob.object === 'shape#knob' && atUnturned.object !== 'shape#plank', JSON.stringify([atEnd, atKnob, atUnturned]))
  await app.ask('edit on', /^edit /)
  const sel = JSON.parse((await app.ask('sel shape#plank', /^sel /)).slice(4))
  check('sel shape#plank outlines it', sel.outlined > 50 && sel.object?.id === 'shape#plank', JSON.stringify(sel).slice(0, 300))
  f = await fresh()
  png(f, join(out, 'sel.png'))
  const cam = JSON.parse((await app.ask('cam frame shape#plank', /^cam /)).slice(4))
  check('cam frame shape#plank frames its turned, stretched triangles', cam.from === 'triangles' && cam.box?.min[0] > 7.2 && cam.box?.max[0] < 8.8 && cam.box?.min[2] < 3.7 && cam.box?.max[2] > 12.3, JSON.stringify(cam))
  f = await fresh()
  png(f, join(out, 'framed.png'))
  // Live: the plank's rot taken away (the knob keeps its local at), sent with `level FILE`; held at tick 0 in edit mode, the
  // app plays tick 0 again with it. The camera back over the level, as the plain app has it.
  await app.ask('cam look 8 15.9 21.4 8 0 8', /^cam /)
  const unrot = edit({ op: 'set-field', kind: 'shape', key: 'plank', field: 'rot', value: null })
  const said = await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  f = await app.until(app.frame().frame + 3)
  png(f, join(out, 'unturned.png'))
  const objs2 = await objectsNow()
  check('a rot taken away live with `level FILE` is taken', unrot.ok === true && !/^Refused/.test(said), said + JSON.stringify(unrot).slice(0, 300))
  check('and objects says the knob moved with it, to [8, 10]', JSON.stringify(objs2['shape#knob']?.pos) === '[8,0,10]' && JSON.stringify(objs2['shape#plank']?.rot) === '[0,0,0]' && objs2['shape#plank']?.transform?.rot?.value === null, JSON.stringify([objs2['shape#knob'], objs2['shape#plank']?.rot]))
  const nowUnturned = await pick([11, 0, 8]), nowEnd = await pick([8, 0, 12])
  check('and the plank is drawn unturned: along x now, not along the map\'s y', nowUnturned.object === 'shape#plank' && nowEnd.object !== 'shape#plank' && f.px(...unturned) !== bg, JSON.stringify([nowUnturned, nowEnd]))
  const d = await app.ask('d', /^tick /)
  writeFileSync(join(out, 'digest.txt'), d + '\n')
} catch (e) {
  check('the app answered', false, e.stack)
} finally {
  await app.close()
  writeFileSync(level, canon)
}
console.log(`passed ${passed} failed ${failed}`)
process.exit(failed ? 1 : 0)
