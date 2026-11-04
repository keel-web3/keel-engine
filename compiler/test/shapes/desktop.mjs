// The editor's shapes in the real desktop app: a steam-mac --play build of field.mol (two shapes on a 16 x 16 level), driven on
// the editor link as the editor drives it. Needs a Mac with a GPU and the app built (yuna):
//   molten build --target steam-mac --play field.mol -o APP_DIR
//   node desktop.mjs APP_DIR/KEEL.app/Contents/MacOS/KEEL MOLTEN_BIN GAME_DIR OUT_DIR
// GAME_DIR holds field.mol and field.level.json (edited here, and put back). It checks the shapes' pixels where the plain
// app's camera over the level puts them, `? X Y`, `objects`, `sel`, `cam frame`, and a move, a delete and a place sent live
// with `level FILE`, and writes PNGs of the frames to OUT_DIR. Prints one line a check and `passed N failed M`.
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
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
const edit = (op) => JSON.parse(spawnSync(molten, ['level', 'edit', level, JSON.stringify(op), '--entry', join(game, 'field.mol'), '--json'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout)

// The plain app's camera over the level (LevelShapes::overview), and the editor camera's axes (right is forward x up: +x to
// the right looking down -z), to say which pixel a spot lands on in a 1280 x 720 frame.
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
try {
  const fresh = async () => app.until(app.frame()?.frame ?? 0)
  let f = await app.until(0)
  f = await app.until(f.frame + 2)
  png(f, join(out, 'start.png'))
  const bg = f.px(4, 4)
  const tower = view([5, 0.5, 5]), block = view([11, 0, 9])
  check('a frame shows both shapes where the camera over the level puts them, on the plain shade', f.px(...tower) !== bg && f.px(...block) !== bg && f.px(640, 30) === bg, JSON.stringify({ bg, tower, block, t: f.px(...tower), b: f.px(...block) }))
  const objects = JSON.parse((await app.ask('objects', /^objects /)).slice(8))
  const ids = objects.objects.map((o) => o.id)
  const towerObj = objects.objects.find((o) => o.id === 'shape#tower')
  check('objects lists both shapes as shape#KEY, with the Crate', ids.includes('shape#tower') && ids.includes('shape#block') && ids.includes('Crate#1'), JSON.stringify(ids))
  check('a shape\'s pos is its level spot, and every value says origin level', JSON.stringify(towerObj?.pos) === '[5,0,5]' && Object.values(towerObj?.values ?? {}).every((v) => v.origin === 'level' && v.level === 'field.level.json') && towerObj?.values?.node?.value?.op === 'union', JSON.stringify(towerObj))
  const at = JSON.parse((await app.ask(`? ${tower[0]} ${tower[1]}`, /^at /)).replace(/^at \d+ \d+ /, ''))
  check('? X Y on the tower says shape#tower, its line the level\'s', at.object === 'shape#tower' && at.table === 'shape' && at.row === 0, JSON.stringify(at))
  const none = JSON.parse((await app.ask('? 640 30', /^at /)).replace(/^at \d+ \d+ /, ''))
  check('and on the shade, nothing', none.table === null, JSON.stringify(none))
  const editOn = await app.ask('edit on', /^edit /)
  check('edit on draws from the editor camera', /"camera": "editor"/.test(editOn), editOn)
  f = await fresh()
  png(f, join(out, 'edit.png'))
  const sel = JSON.parse((await app.ask('sel shape#block', /^sel /)).slice(4))
  check('sel shape#block outlines it', sel.outlined > 50 && sel.object?.id === 'shape#block', JSON.stringify(sel).slice(0, 300))
  f = await fresh()
  png(f, join(out, 'sel.png'))
  const framed = await app.ask('cam frame shape#tower', /^cam /)
  const cam = JSON.parse(framed.slice(4))
  check('cam frame shape#tower frames its triangles, the target on it', cam.from === 'triangles' && cam.box?.min[0] > 3.5 && cam.box?.max[0] < 6.5 && cam.box?.max[1] > 2 && Math.hypot(cam.target[0] - 5, cam.target[2] - 5) < 1.5 && cam.distance > 1 && cam.distance < 40, framed)
  f = await fresh()
  png(f, join(out, 'framed.png'))
  const centre = f.px(640, 360)
  check('and the frame shows it in the middle', centre !== bg, centre)
  await app.ask('cam look 8 15.9 21.4 8 0 8', /^cam /)
  // Live: a move, then `level FILE`; held at tick 0, the app plays tick 0 again with it.
  f = await fresh()
  const was = view([5, 0.5, 5])
  const moved = edit({ op: 'move', kind: 'shape', key: 'tower', at: [12, 3] })
  const said = await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  f = await app.until(f.frame + 3)
  png(f, join(out, 'moved.png'))
  const objs2 = JSON.parse((await app.ask('objects', /^objects /)).slice(8))
  check('a move sent live with `level FILE` is taken', moved.ok === true && !/^Refused/.test(said), said + JSON.stringify(moved).slice(0, 300))
  check('and objects says the new spot', JSON.stringify(objs2.objects.find((o) => o.id === 'shape#tower')?.pos) === '[12,0,3]', JSON.stringify(objs2.objects.map((o) => [o.id, o.pos])))
  const at2 = JSON.parse((await app.ask(`? ${view([12, 0.5, 3]).join(' ')}`, /^at /)).replace(/^at \d+ \d+ /, ''))
  const at3 = JSON.parse((await app.ask(`? ${was.join(' ')}`, /^at /)).replace(/^at \d+ \d+ /, ''))
  check('and the tower is drawn at the new spot, and not the old', at2.object === 'shape#tower' && at3.object !== 'shape#tower', JSON.stringify([at2, at3]))
  const gone = edit({ op: 'delete', kind: 'shape', key: 'block' })
  await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  const placed = edit({ op: 'place', kind: 'shape', key: 'dome', at: [4, 11], fields: { node: { shape: 'sphere', params: { radius: 1.2 } } } })
  await app.ask(`level ${level}`, /^(Took|Refused) the level/)
  const objs3 = JSON.parse((await app.ask('objects', /^objects /)).slice(8)).objects.map((o) => o.id)
  const at4 = JSON.parse((await app.ask(`? ${view([4, 0, 11]).join(' ')}`, /^at /)).replace(/^at \d+ \d+ /, ''))
  f = await app.until(app.frame().frame + 1)
  png(f, join(out, 'placed.png'))
  check('a delete and a place sent live: block is gone, dome is there and drawn', gone.ok && placed.ok && !objs3.includes('shape#block') && objs3.includes('shape#dome') && at4.object === 'shape#dome', JSON.stringify([objs3, at4, placed.diagnostics]))
  const d = await app.ask('d', /^tick /)
  check('the digest is the game\'s own: shapes are drawn, not played', /"digest"/.test(d), d)
  writeFileSync(join(out, 'digest.txt'), d + '\n')
} catch (e) {
  check('the app answered', false, e.stack)
} finally {
  await app.close()
  writeFileSync(level, canon)
}
console.log(`passed ${passed} failed ${failed}`)
process.exit(failed ? 1 : 0)
