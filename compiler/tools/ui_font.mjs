// Writes compiler/src/ui_font.inc: the UI layer's vector font (M17), from packages/ui's generated family. Each glyph there is a
// few strokes on named lines (genfont.ts GLYPHS); here they're resolved once, on a 16-unit cap grid with DEFAULT_FONT's shape
// and softer corners, into whole-unit polylines. The layer draws them as capsules at any size, so text is crisp at every scale.
// The font is the engine's own (MIT, as the repo). `node compiler/tools/ui_font.mjs --check` fails if the file is stale.
import { createHash } from 'node:crypto'
import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const source = join(here, '../../packages/ui/src/genfont.ts')
const out = join(here, '../src/ui_font.inc')
const text = readFileSync(source, 'utf8')
const table = text.slice(text.indexOf('export const GLYPHS'), text.indexOf('];', text.indexOf('export const GLYPHS')))
const glyphs = [...table.matchAll(/\[(0x[0-9a-f]+|\d+), "(\w)", "([^"]*)"\]/g)].map((m) => [Number(m[1]), m[2], m[3]])
if (glyphs.length < 100) throw new Error(`read only ${glyphs.length} glyphs from ${source}`)

// DEFAULT_FONT at a 16-unit cap: genfont.ts metricsOf and widthOf, with the corner cut at 3 units for a vector's curve.
const C = 16, X = 11, D = 4, B = 9, STROKE = 2, R = 3
const widthOf = (cls) => ({ n: B, w: B + 2, s: 7, t: B - 1, i: 1, o: Math.max(5 + 2 * (STROKE - 1), B), d: Math.max(5, B), I: 7 })[cls]
const X_RE = /^(-?\d*\.?\d+)([+-](?:\d+|i))?$/
const Y_RE = /^(\d*\.?\d+)?([abxcdhkst])?([+-](?:\d+|r))?$/
function rowOf(tok, W) {
  const [, num, line, off] = Y_RE.exec(tok) ?? []
  const lineRow = (l) => ({ b: 0, x: X - 1, c: C - 1, d: -D, h: Math.round((C - 1) / 2), k: Math.round((X - 1) / 2), s: Math.min(X - 1, C - 3), t: X - 1 + Math.round((C - X) / 2), a: C - 1 })[l ?? 'c']
  let y = num !== undefined ? Math.round(Number(num) * lineRow(line ?? 'c')) : lineRow(line)
  if (off === '+r' || off === '-r') {
    const h = Math.round((C - 1) / 2)
    const r = Math.max(1, Math.min(Math.floor((W - 1) / 2), C - 2 - h, h - 1, X - 3))
    return y + (off === '+r' ? r : -r)
  }
  return y + (off ? Number(off) : 0)
}
function parse(src, W) {
  const subs = []
  let cur = null
  for (let tok of src.trim().split(/\s+/)) {
    let fill = false
    if (tok === 'Z') { if (cur) cur.closed = true; continue }
    if (tok.startsWith('F')) { fill = true; tok = tok.slice(1) }
    let move = false
    if (tok.startsWith('M')) { move = true; tok = tok.slice(1) } else if (tok.startsWith('L')) tok = tok.slice(1)
    const must = tok.endsWith('^')
    const soft = must || tok.endsWith('~')
    if (soft) tok = tok.slice(0, -1)
    const [xs, ys] = tok.split(',')
    const mx = X_RE.exec(xs)
    const off = mx[2] === '+i' ? (W >= 5 ? 1 : 0) : mx[2] === '-i' ? (W >= 5 ? -1 : 0) : mx[2] ? Number(mx[2]) : 0
    const x = Math.round(Number(mx[1]) * (W - 1)) + off
    const pt = { x: Math.max(0, Math.min(W - 1, x)), y: rowOf(ys, W), soft, must }
    if (move || !cur) { cur = { pts: [pt], closed: false, fill }; subs.push(cur) } else cur.pts.push(pt)
  }
  return subs
}
// genfont.ts soften: each soft corner becomes two points, cut back along both strokes.
function soften(sub) {
  const p = sub.pts, n = p.length
  if (n < 3) return p
  const out = []
  for (let i = 0; i < n; i += 1) {
    const q = p[i]
    const interior = sub.closed || (i > 0 && i < n - 1)
    if (!q.soft || !interior) { out.push(q); continue }
    const a = p[(i - 1 + n) % n], b = p[(i + 1) % n]
    const la = Math.max(Math.abs(a.x - q.x), Math.abs(a.y - q.y)), lb = Math.max(Math.abs(b.x - q.x), Math.abs(b.y - q.y))
    const room = (t, len) => (t.soft && (sub.closed || (t !== p[0] && t !== p[n - 1])) ? Math.floor(len / 2) : len)
    const k = Math.min(R, room(a, la), room(b, lb))
    if (k <= 0) { out.push(q); continue }
    const toward = (t, len) => ({ x: q.x + Math.round(((t.x - q.x) / len) * k), y: q.y + Math.round(((t.y - q.y) / len) * k) })
    out.push(toward(a, la), toward(b, lb))
  }
  return out
}

// Marks the pixel family keeps a pixel or two long (it draws them at 5 to 16 pixels), drawn here at a vector's length.
const longer = { 33: ['b+2', 'b+5'], 63: ['b+2', 'b+5'], 34: ['c-1', 'c-4'], 39: ['c-1', 'c-4'], 96: ['c-1', 'c-4'] }
const replaced = { 44: { W: 3, paths: [{ pts: [{ x: 2, y: 1 }, { x: 0, y: -3 }], closed: false, fill: false }] },
                   59: { W: 3, paths: [{ pts: [{ x: 2, y: 7 }], closed: false, fill: false }, { pts: [{ x: 2, y: 1 }, { x: 0, y: -3 }], closed: false, fill: false }] } }

// Each glyph: code, advance, how many paths, then each path: flags (1 closed, 2 filled), points, then x,y pairs (y up from
// the baseline). Space is a glyph with no paths.
const numbers = [32, 7, 0]
for (const [code, cls, written] of glyphs) {
  const src = longer[code] ? written.replaceAll(longer[code][0], longer[code][1]) : written
  const W = replaced[code]?.W ?? widthOf(cls)
  const subs = replaced[code]?.paths ?? parse(src, W).map((s) => ({ ...s, pts: soften(s) }))
  if (code === 48 && W >= 7) subs.push({ pts: [{ x: Math.floor(W / 2), y: Math.round((C - 1) / 2) }], closed: false, fill: false })
  numbers.push(code, W + 3, subs.length)
  for (const s of subs) {
    numbers.push((s.closed ? 1 : 0) | (s.fill ? 2 : 0), s.pts.length)
    for (const q of s.pts) numbers.push(q.x, q.y)
  }
}
const data = numbers.join(',')
const digest = createHash('sha256').update(data).digest('hex').slice(0, 16)
const lines = []
for (let i = 0; i < data.length; i += 110) lines.push(data.slice(i, i + 110))
const file = `// Generated by compiler/tools/ui_font.mjs from packages/ui/src/genfont.ts. Do not edit.\n// The UI layer's vector font: ${glyphs.length + 1} glyphs, cap 16 units, x-height ${X - 1}, descender ${D}, line 24. sha256 ${digest}.\n#define MOLTEN_UI_FONT_DIGEST "${digest}"\n#define MOLTEN_UI_FONT \\\n${lines.map((l) => `  "${l}"`).join(' \\\n')}\n`
if (process.argv.includes('--check')) {
  if (readFileSync(out, 'utf8') !== file) { console.error('compiler/src/ui_font.inc is stale: node compiler/tools/ui_font.mjs'); process.exit(1) }
  console.log('ui_font.inc is current')
} else {
  writeFileSync(out, file)
  console.log(`wrote ${out}: ${glyphs.length + 1} glyphs, ${numbers.length} numbers, ${digest}`)
}
