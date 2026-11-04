// Makes the import fixtures beside this file. Every one is generated here, from nothing downloaded; SOURCES.md says how.
//
//   node --import ./packages/recipes/tools/engine-resolve.mjs compiler/test/import/fixtures/make.mjs [--ogg]
//
// tiles.png, glyphs.ttf, glyphs.otf, tone.wav and tone-float.wav are written by this script's own encoders; post.glb by
// packages/import's writeGlb, with one animation added. --ogg also remakes tone.ogg from tone.wav with this machine's
// ffmpeg (its native Vorbis encoder); without it tone.ogg is left as committed, since another ffmpeg may write other bytes.
import { execFileSync } from 'node:child_process'
import { writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { addBox, buildGltf, encodePng, meshData } from '../../../../packages/import/src/index.ts'

const here = dirname(fileURLToPath(import.meta.url))

// --- tiles.png: 20 x 12, 12 colours, a soft alpha edge: not whole tiles, not powers of two, more colours than tiles-8 keeps.
{
  const w = 20, h = 12
  const data = new Uint8Array(w * h * 4)
  const ramp = [[16, 24, 48], [40, 60, 120], [70, 110, 190], [120, 170, 230], [200, 220, 250], [250, 240, 200], [240, 190, 90], [210, 120, 40], [160, 60, 30], [90, 30, 40], [60, 140, 70], [30, 80, 50]]
  for (let y = 0; y < h; y += 1) for (let x = 0; x < w; x += 1) {
    const c = ramp[(Math.floor(x / 2) + y) % ramp.length]
    const i = (y * w + x) * 4
    data[i] = c[0]; data[i + 1] = c[1]; data[i + 2] = c[2]
    data[i + 3] = x === 0 || y === 0 ? 0 : x === w - 1 ? 160 : 255
  }
  writeFileSync(join(here, 'tiles.png'), encodePng({ width: w, height: h, data }))
}

// --- tone.wav: 0.5 s, 22050 Hz, stereo, PCM 16 (440 Hz left, 660 Hz right); tone-float.wav: 0.25 s, 11025 Hz, mono, float 32.
function wav(rate, channels, frames, fmt, sample) {
  const bytes = fmt === 3 ? 4 : 2
  const size = frames * channels * bytes
  const b = Buffer.alloc(44 + size)
  b.write('RIFF', 0); b.writeUInt32LE(36 + size, 4); b.write('WAVE', 8); b.write('fmt ', 12)
  b.writeUInt32LE(16, 16); b.writeUInt16LE(fmt, 20); b.writeUInt16LE(channels, 22); b.writeUInt32LE(rate, 24)
  b.writeUInt32LE(rate * channels * bytes, 28); b.writeUInt16LE(channels * bytes, 32); b.writeUInt16LE(bytes * 8, 34)
  b.write('data', 36); b.writeUInt32LE(size, 40)
  for (let f = 0; f < frames; f += 1) for (let c = 0; c < channels; c += 1) {
    const v = sample(f, c), at = 44 + (f * channels + c) * bytes
    if (fmt === 3) b.writeFloatLE(v, at)
    else b.writeInt16LE(Math.round(v * 32767), at)
  }
  return b
}
writeFileSync(join(here, 'tone.wav'), wav(22050, 2, 11025, 1, (f, c) => 0.5 * Math.sin((2 * Math.PI * (c === 0 ? 440 : 660) * f) / 22050)))
writeFileSync(join(here, 'tone-float.wav'), wav(11025, 1, 2756, 3, (f) => 0.25 * Math.sin((2 * Math.PI * 330 * f) / 11025)))
if (process.argv.includes('--ogg')) {
  execFileSync('ffmpeg', ['-v', 'error', '-y', '-i', join(here, 'tone.wav'), '-map_metadata', '-1', '-fflags', '+bitexact', '-flags:a', '+bitexact', '-c:a', 'vorbis', '-strict', '-2', join(here, 'tone.ogg')])
}

// --- glyphs.ttf and glyphs.otf: every printable ASCII code, each a box (a ring for odd codes) sized by its code, so
// each glyph differs. 1000 units an em; TrueType quadratic outlines (all on-curve) and CFF Type 2 charstrings.
const codes = Array.from({ length: 95 }, (_, i) => 32 + i)
const shape = (code) => {
  if (code === 32) return []
  const w = 300 + (code % 7) * 60, top = 450 + (code % 5) * 60, low = code % 3 === 0 ? -150 : 0
  const outer = [[60, low], [60 + w, low], [60 + w, top], [60, top]]
  if (code % 2 === 0) return [outer]
  const t = 80
  return [outer, [[60 + t, low + t], [60 + t, top - t], [60 + w - t, top - t], [60 + w - t, low + t]]]  // A hole, wound the other way.
}
const advance = (code) => (code === 32 ? 300 : 300 + (code % 7) * 60 + 120)

const be = { u16: (v) => [(v >> 8) & 255, v & 255], i16: (v) => [((v & 0xffff) >> 8) & 255, v & 255], u32: (v) => [(v >>> 24) & 255, (v >>> 16) & 255, (v >>> 8) & 255, v & 255] }
const pad4 = (a) => { while (a.length % 4) a.push(0); return a }
function sfnt(tag, tables) {
  const names = Object.keys(tables).sort()
  const n = names.length
  let p = 1, e = 0
  while (p * 2 <= n) { p *= 2; e += 1 }
  const head = [...(tag === 'OTTO' ? [0x4f, 0x54, 0x54, 0x4f] : be.u32(0x00010000)), ...be.u16(n), ...be.u16(p * 16), ...be.u16(e), ...be.u16(n * 16 - p * 16)]
  let offset = 12 + n * 16
  const dir = [], body = []
  const sum = (a) => { let s = 0; for (let i = 0; i < a.length; i += 4) s = (s + ((a[i] << 24) | (a[i + 1] << 16) | (a[i + 2] << 8) | a[i + 3])) >>> 0; return s }
  for (const name of names) {
    const t = tables[name]
    const padded = pad4([...t])
    dir.push(...[...name].map((c) => c.charCodeAt(0)), ...be.u32(sum(padded)), ...be.u32(offset), ...be.u32(t.length))
    body.push(...padded)
    offset += padded.length
  }
  return Buffer.from([...head, ...dir, ...body])
}
function common(glyphCount, family, cff) {
  const cmap = (() => {
    // Format 4: one segment 32..126 mapping to glyphs 1..95, then the 0xFFFF end segment.
    const seg = [[32, 126, 1 - 32], [0xffff, 0xffff, 1]]
    const sub = [...be.u16(4), ...be.u16(16 + seg.length * 8), ...be.u16(0), ...be.u16(seg.length * 2), ...be.u16(2), ...be.u16(0), ...be.u16(seg.length * 2 - 2)]
    for (const s of seg) sub.push(...be.u16(s[1]))
    sub.push(...be.u16(0))
    for (const s of seg) sub.push(...be.u16(s[0]))
    for (const s of seg) sub.push(...be.i16(s[2]))
    for (const _s of seg) sub.push(...be.u16(0))
    return [...be.u16(0), ...be.u16(1), ...be.u16(3), ...be.u16(1), ...be.u32(12), ...sub]
  })()
  const head = [...be.u32(0x00010000), ...be.u32(0x00010000), ...be.u32(0), ...be.u32(0x5f0f3cf5), ...be.u16(0), ...be.u16(1000), ...Array(16).fill(0), ...be.i16(0), ...be.i16(-150), ...be.i16(900), ...be.i16(800), ...be.u16(0), ...be.u16(8), ...be.i16(2), ...be.i16(0), ...be.i16(0)]
  const hhea = [...be.u32(0x00010000), ...be.i16(800), ...be.i16(-200), ...be.i16(100), ...be.u16(900), ...be.i16(0), ...be.i16(0), ...be.i16(900), ...be.i16(1), ...be.i16(0), ...be.i16(0), ...Array(8).fill(0), ...be.i16(0), ...be.u16(glyphCount)]
  const hmtx = [...be.u16(500), ...be.i16(0)]
  for (const c of codes) hmtx.push(...be.u16(advance(c)), ...be.i16(c === 32 ? 0 : 60))
  const maxp = cff ? [...be.u32(0x00005000), ...be.u16(glyphCount)] : [...be.u32(0x00010000), ...be.u16(glyphCount), ...be.u16(8), ...be.u16(2), ...Array(22).fill(0)]
  const strings = [[1, family], [2, 'Regular'], [4, family + ' Regular'], [6, family.replace(/ /g, '') + '-Regular']]
  const store = []
  const recs = []
  for (const [id, text] of strings) {
    const utf16 = [...text].flatMap((ch) => be.u16(ch.charCodeAt(0)))
    recs.push(...be.u16(3), ...be.u16(1), ...be.u16(0x409), ...be.u16(id), ...be.u16(utf16.length), ...be.u16(store.length))
    store.push(...utf16)
  }
  const name = [...be.u16(0), ...be.u16(strings.length), ...be.u16(6 + recs.length), ...recs, ...store]
  const post = [...be.u32(0x00030000), ...Array(28).fill(0)]
  return { cmap, head, hhea, hmtx, maxp, name, post }
}

{
  // TrueType: glyph 0 .notdef (empty), then one per code.
  const glyf = [], loca = [0]
  for (const c of [null, ...codes]) {
    const contours = c === null ? [] : shape(c)
    if (contours.length > 0) {
      const pts = contours.flat()
      const xs = pts.map((p) => p[0]), ys = pts.map((p) => p[1])
      const g = [...be.i16(contours.length), ...be.i16(Math.min(...xs)), ...be.i16(Math.min(...ys)), ...be.i16(Math.max(...xs)), ...be.i16(Math.max(...ys))]
      let end = -1
      for (const k of contours) { end += k.length; g.push(...be.u16(end)) }
      g.push(...be.u16(0))
      for (const _p of pts) g.push(1)
      let px = 0, py = 0
      for (const p of pts) { g.push(...be.i16(p[0] - px)); px = p[0] }
      for (const p of pts) { g.push(...be.i16(p[1] - py)); py = p[1] }
      if (g.length % 2) g.push(0)
      glyf.push(...g)
    }
    loca.push(glyf.length / 2)
  }
  const t = common(codes.length + 1, 'Keel Test Boxes', false)
  writeFileSync(join(here, 'glyphs.ttf'), sfnt('true', { cmap: t.cmap, glyf, head: t.head, hhea: t.hhea, hmtx: t.hmtx, loca: loca.flatMap((v) => be.u16(v)), maxp: t.maxp, name: t.name, post: t.post }))
}

{
  // CFF: the same boxes as Type 2 charstrings; numbers as 28 hi lo, operators rmoveto 21, rlineto 5, endchar 14.
  const num = (v) => [28, ...be.i16(v)]
  const charstrings = [[14]]
  for (const c of codes) {
    const cs = []
    let px = 0, py = 0
    for (const k of shape(c)) {
      cs.push(...num(k[0][0] - px), ...num(k[0][1] - py), 21)
      for (let i = 1; i < k.length; i += 1) cs.push(...num(k[i][0] - k[i - 1][0]), ...num(k[i][1] - k[i - 1][1]), 5)
      px = k[k.length - 1][0]; py = k[k.length - 1][1]
    }
    cs.push(14)
    charstrings.push(cs)
  }
  const index = (items) => {
    if (items.length === 0) return [0, 0]
    const total = items.reduce((n, x) => n + x.length, 0) + 1
    const off = total < 256 ? 1 : total < 65536 ? 2 : 4
    const out = [...be.u16(items.length), off]
    let at = 1
    const put = (v) => out.push(...(off === 1 ? [v] : off === 2 ? be.u16(v) : be.u32(v)))
    put(at)
    for (const x of items) { at += x.length; put(at) }
    for (const x of items) out.push(...x)
    return out
  }
  const int5 = (v) => [29, ...be.u32(v >>> 0)]
  const fontName = [...'KeelTestBoxes'].map((ch) => ch.charCodeAt(0))
  const priv = [...num(0), 20, ...num(0), 21]  // defaultWidthX 0, nominalWidthX 0.
  const header = [1, 0, 4, 4]
  const nameIndex = index([fontName])
  const stringIndex = index([])
  const gsubrs = index([])
  const charIndex = index(charstrings)
  // The Top DICT's size is fixed (5-byte ints), so offsets can be worked out before it's written.
  const top = (cs, pOff) => [...int5(cs), 17, ...int5(priv.length), ...int5(pOff), 18]
  const topLen = index([top(0, 0)]).length
  const csOffset = header.length + nameIndex.length + topLen + stringIndex.length + gsubrs.length
  const privOffset = csOffset + charIndex.length
  const cff = [...header, ...nameIndex, ...index([top(csOffset, privOffset)]), ...stringIndex, ...gsubrs, ...charIndex, ...priv]
  const t = common(codes.length + 1, 'Keel Test Boxes CFF', true)
  writeFileSync(join(here, 'glyphs.otf'), sfnt('OTTO', { 'CFF ': cff, cmap: t.cmap, head: t.head, hhea: t.hhea, hmtx: t.hmtx, maxp: t.maxp, name: t.name, post: t.post }))
}

// --- post.glb: a post of two boxes, the lower skinned to Base and the upper to Top, and one animation turning Top.
{
  const lower = meshData(), upper = meshData()
  addBox(lower, [0, 0.25, 0], [0.12, 0.25, 0.12], { joints: [0], weights: [1] })
  addBox(upper, [0, 0.7, 0], [0.18, 0.2, 0.18], { joints: [1], weights: [1] })
  const { json, bin } = buildGltf({
    nodes: [{ name: 'Base', t: [0, 0, 0] }, { name: 'Top', parent: 0, t: [0, 0.5, 0] }, { name: 'Post' }, { name: 'PostMesh', parent: 2, mesh: 0, skin: 0 }],
    meshes: [{ name: 'Post', primitives: [{ mesh: lower, material: 0, skinned: true }, { mesh: upper, material: 1, skinned: true }] }],
    materials: [{ name: 'Wood', colour: [0.45, 0.28, 0.12, 1] }, { name: 'Cap', colour: [0.8, 0.2, 0.15, 1] }],
    skins: [{ name: 'Rig', joints: [0, 1] }],
  })
  // One animation: Top's rotation at 0 s and 1 s. Its two accessors go at the buffer's end.
  const extra = new Float32Array([0, 1, 0, 0, 0, 1, 0, 0.3826834, 0, 0.9238795])
  const pad = (4 - (bin.length % 4)) % 4
  const at = bin.length + pad
  const all = new Uint8Array(at + extra.byteLength)
  all.set(bin, 0); all.set(new Uint8Array(extra.buffer), at)
  json.buffers[0].byteLength = all.length
  const views = json.bufferViews, accessors = json.accessors
  views.push({ buffer: 0, byteOffset: at, byteLength: 8 }, { buffer: 0, byteOffset: at + 8, byteLength: 32 })
  accessors.push({ bufferView: views.length - 2, componentType: 5126, count: 2, type: 'SCALAR', min: [0], max: [1] }, { bufferView: views.length - 1, componentType: 5126, count: 2, type: 'VEC4' })
  json.animations = [{ name: 'Sway', samplers: [{ input: accessors.length - 2, output: accessors.length - 1, interpolation: 'LINEAR' }], channels: [{ sampler: 0, target: { node: 1, path: 'rotation' } }] }]
  const text = new TextEncoder().encode(JSON.stringify(json))
  const jpad = (4 - (text.length % 4)) % 4, bpad = (4 - (all.length % 4)) % 4
  const total = 12 + 8 + text.length + jpad + 8 + all.length + bpad
  const out = Buffer.alloc(total)
  out.writeUInt32LE(0x46546c67, 0); out.writeUInt32LE(2, 4); out.writeUInt32LE(total, 8)
  out.writeUInt32LE(text.length + jpad, 12); out.writeUInt32LE(0x4e4f534a, 16)
  out.set(text, 20); out.fill(0x20, 20 + text.length, 20 + text.length + jpad)
  const b0 = 20 + text.length + jpad
  out.writeUInt32LE(all.length + bpad, b0); out.writeUInt32LE(0x004e4942, b0 + 4)
  out.set(all, b0 + 8)
  writeFileSync(join(here, 'post.glb'), out)
}
