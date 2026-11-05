// The UI kit (M18) in the real desktop play app, on the editor link: examples/kit's hangar built with
// `molten build --target steam-mac --play`. Not in run.mjs: it needs that build (SDL, a GPU and a window).
//   node compiler/test/ui/kit_app.mjs EXE [STILLS_DIR]    (EXE: the build's KEEL.app/Contents/MacOS/KEEL)
// With STILLS_DIR it saves the picture at the theme's kit, another seed and another family there as PNGs.
import { mkdirSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { tmpdir } from 'node:os'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { deflateSync } from 'node:zlib'

const here = dirname(fileURLToPath(import.meta.url))
const [exe, stills] = process.argv.slice(2)
const { open } = await import(pathToFileURL(join(here, '../../../native/platform/desktop/tools/editor_link.mjs')).href)
const app = await open(exe, { frames: join(tmpdir(), `kit-app-${process.pid}.frames`), args: [] })
let passed = 0, failed = 0
const check = (name, ok, why = '') => { if (ok) passed += 1; else failed += 1, console.log(`FAIL ${name} ${String(why).slice(0, 500)}`) }
const obj = (l) => JSON.parse(l.slice(l.indexOf('{')))
const say = (line, re) => app.ask(line, re, 20000)
const next = async () => app.until(app.frame().frame + 1)
const settle = async () => { for (let i = 0; i < 3; i += 1) await next() }

// A frame as a PNG (RGB), for the stills.
const crcs = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k += 1) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c })
const crc = (d) => { let c = -1; for (const x of d) c = crcs[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0 }
const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]) }
const png = (f, file) => {
  const raw = Buffer.alloc((f.width * 3 + 1) * f.height)
  for (let y = 0; y < f.height; y += 1) {
    for (let x = 0; x < f.width; x += 1) {
      const v = f.px(x, y), at = y * (f.width * 3 + 1) + 1 + x * 3
      raw[at] = v >> 16, raw[at + 1] = (v >> 8) & 255, raw[at + 2] = v & 255
    }
  }
  const head = Buffer.alloc(13)
  head.writeUInt32BE(f.width, 0), head.writeUInt32BE(f.height, 4), (head[8] = 8), (head[9] = 2)
  writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]))
}
const still = (name) => { if (stills) mkdirSync(stills, { recursive: true }), png(app.frame(), join(stills, `kit-${name}.png`)) }
// How many sampled pixels differ inside and outside a rect, between two frames.
const differ = (a, b, [rx, ry, rw, rh]) => {
  let inside = 0, outside = 0
  for (let y = 0; y < a.height; y += 2) {
    for (let x = 0; x < a.width; x += 2) {
      if (a.px(x, y) === b.px(x, y)) continue
      if (x >= rx && y >= ry && x < rx + rw && y < ry + rh) inside += 1
      else outside += 1
    }
  }
  return { inside, outside }
}

try {
  for (let i = 0; i < 2000 && app.frame().tick < 10; i += 1) await next()
  // The game is paused by nothing, so its own pixels move only where it draws; the kit lines change the layer's alone.
  const theme = obj(await say('kit', /^kit |^Refused/))
  check('kit says the theme\'s kit: scifi, seed 7, version 1, with its key and digest', theme.family === 'scifi' && theme.seed === 7 && theme.version === 1 && /^[0-9a-f]{16}$/.test(theme.digest) && theme.said === false, JSON.stringify(theme))
  const o = obj(await say('objects', /^objects /))
  const ui = o.objects.filter((x) => x.what === 'ui')
  const bay = ui.find((x) => x.id === 'ui:Bay')
  const slot = ui.find((x) => x.type === 'slot')
  check('objects lists the kit game\'s elements, each ui:ID', ui.length > 10 && bay && slot, JSON.stringify(ui.map((x) => x.id)))
  const [sx, sy, sw, sh] = slot.rect
  const at = obj(await say(`? ${sx + (sw >> 1)} ${sy + (sh >> 1)}`, /^at /))
  check('? X Y over a kit-drawn slot names it', at.id === slot.id && at.layer === 'ui', JSON.stringify(at))
  const sel = obj(await say(`sel ${slot.id}`, /^sel |^Refused/))
  check('sel ui:ID outlines a kit-drawn slot', sel.outlined > 0 && sel.object?.id === slot.id, JSON.stringify(sel))
  await say('sel', /^sel /)
  await settle()
  const first = app.frame()
  still('scifi-seed7')

  const seeded = obj(await say('kit seed 8', /^kit |^Refused/))
  check('kit seed 8 previews another kit: another key and digest, said', seeded.seed === 8 && seeded.said === true && seeded.digest !== theme.digest && seeded.family === 'scifi', JSON.stringify(seeded))
  await settle()
  const eight = app.frame()
  const d8 = differ(first, eight, bay.rect)
  check('and the Bay\'s pixels change with it', d8.inside > 20, JSON.stringify(d8))
  still('scifi-seed8')

  const fam = obj(await say('kit family fantasy', /^kit |^Refused/))
  check('kit family fantasy previews that family at the seed said', fam.family === 'fantasy' && fam.seed === 8 && fam.digest !== seeded.digest, JSON.stringify(fam))
  await settle()
  still('fantasy-seed8')
  const pix = obj(await say('kit family pixel', /^kit |^Refused/))
  check('kit family pixel', pix.family === 'pixel' && pix.digest !== fam.digest, JSON.stringify(pix))
  await settle()
  still('pixel-seed8')

  const rolled = obj(await say('kit reroll', /^kit |^Refused/))
  check('kit reroll moves to another seed of the family', rolled.family === 'pixel' && rolled.seed !== 8 && rolled.digest !== pix.digest, JSON.stringify(rolled))
  const made = rolled.made

  const back = obj(await say('kit game', /^kit |^Refused/))
  check('kit game goes back to the theme\'s kit, by its key: nothing new is made', back.digest === theme.digest && back.said === false && back.made === made && back.hits > rolled.hits, JSON.stringify([rolled, back]))
  await settle()
  const again = app.frame()
  const d0 = differ(first, again, bay.rect)
  // The Bay's surface is translucent over the game's moving picture, so a few of its pixels move with the game: drawn as it
  // was is a small part of what a seed changed there.
  check('and the Bay is drawn as it was', d0.inside * 20 < d8.inside, JSON.stringify({ back: d0, seed8: d8 }))
  const reseed = obj(await say('kit seed 8', /^kit |^Refused/))
  check('kit seed 8 again is the same kit, from the cache', reseed.digest === seeded.digest && reseed.made === made, JSON.stringify(reseed))
  await say('kit game', /^kit |^Refused/)

  check('kit seed with no number is refused', (await say('kit seed x', /^kit |^Refused/)).startsWith('Refused kit seed x'))
  check('kit family with no family is refused', (await say('kit family wood', /^kit |^Refused/)).startsWith('Refused kit family wood'))
  check('kit with another word is refused', (await say('kit spin', /^kit |^Refused/)).startsWith('Refused kit spin'))
  const after = obj(await say('objects', /^objects /))
  check('the game\'s own values never saw a kit line', JSON.stringify(after.objects.find((x) => x.id === 'ship')?.values?.launched) === JSON.stringify(o.objects.find((x) => x.id === 'ship')?.values?.launched), JSON.stringify(after.objects.find((x) => x.id === 'ship')))
} catch (e) {
  failed += 1
  console.log(`FAIL ${e.message}`)
} finally {
  await app.close()
}
console.log(`${passed} passed, ${failed} failed`)
process.exit(failed ? 1 : 0)
