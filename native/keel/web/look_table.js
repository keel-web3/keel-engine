// native/keel/src/bake/look_table.cpp (@keel-engine/bake looks.ts as the C++ has it): the look table and its five textures, in the
// same order of operations, so the same add() calls give the same texels to the byte. Ramps come from colour.js (fdlibm), as native.
// The C++'s tuple keys are strings here, equal exactly when the tuples are (String(-0) is "0", every NaN one "NaN").
import { ramp_colours, js_round, finish_ordinal, LookFinish } from './colour.js'

export const kLookSlots = 32
export const kPaletteRow = 4096
export const kLookTexels = kLookSlots / 4
export const kLooksPerRow = 512
export const kPaintsPerRow = 2048
export const kPlacesPerRow = 1024
export const kDecalAtlas = 1024

const PATTERNS = ['none', 'stripes', 'bands', 'spots', 'checks', 'camo', 'gradient', 'trim', 'windows']
const SCREENS = ['style', 'none', 'bayer2', 'bayer4', 'bayer8', 'chunky', 'lines', 'diagonal', 'hatch', 'ign', 'checker', 'weave', 'halftone', 'coarse_dot']
const SHEENS = ['none', 'side', 'top', 'glass']
const WALLS = ['none', 'brick', 'panel', 'corrugated', 'siding', 'stucco', 'glass', 'stone', 'barrier']
const ROLES = ['skin', 'fur', 'fur_alt', 'hair', 'cloth', 'cloth_alt', 'accent', 'dark', 'blush', 'eye', 'primary', 'secondary', 'trim', 'detail', 'glow', 'metal']
const enumOf = (names) => Object.freeze(Object.fromEntries(names.map((n) => [n, n])))
export const PatternKind = enumOf(PATTERNS)
export const PaintScreen = enumOf(SCREENS)
export const PaintSheen = enumOf(SHEENS)
export const WallMaterial = enumOf(WALLS)
export const LookRole = enumOf(ROLES)
const ord = (names, v, fallback) => { const i = names.indexOf(v ?? fallback); if (i < 0) throw new Error('look_table: no ' + v); return i }

/** RoleLook with the C++ defaults. */
export const role_look = (r = {}) => ({ hue: 0, chroma: 0, light: 0.6, span: 0.4, finish: LookFinish.matte, pattern: { kind: 'none', freq: 1, angle: 0, width: 4, shift: 0 }, ...r })
/** SlotPaint with the C++ defaults. */
export const slot_paint = (p = {}) => ({ look: role_look(), ink: null, screen: 'style', dither: null, sheen: 'none', decal: null, body_space: false, mirror: null, detail: null, ...p })

const pattern_of = (r) => ({ kind: 'none', freq: 1, angle: 0, width: 4, shift: 0, ...(r.pattern ?? {}) })
const toU32 = (v) => v >>> 0
const toI32 = (v) => v | 0
const n = (v) => String(v)

export function wall_detail_bits(d) {
  const m = d ? ord(WALLS, d.material, 'none') : 0
  if (!d || m === 0) return 0
  const q = (v, dflt) => (Math.max(0.0, Math.min(15.0, js_round((v ?? dflt) * 15))) >>> 0)
  const scales = [1, 2, 0.5, 4]
  const want = d.scale ?? 1
  let scale = 0
  for (let i = 0; i < 4; i++) if (scales[i] === want) { scale = i; break }
  return (m | (q(d.grime, 0.4) << 4) | (q(d.foot, 0.6) << 8) | ((d.edge ?? true) ? 1 << 12 : 0) | (scale << 13)) >>> 0
}

export class LookTable {
  constructor(ramp_length = 5) {
    this.ramp_length_ = ramp_length
    this.colours_ = []
    this.ramps_ = new Map()
    this.paints_ = new Map()
    this.paint_rows_ = []
    this.looks_ = new Map()
    this.rows_ = []
    this.version_ = 0
    this.decal_at_ = new Map()
    this.atlas_ = new Uint8Array(kDecalAtlas * 16 * 4)
    this.atlas_rows_ = 16
    this.shelf_x_ = 0
    this.shelf_y_ = 0
    this.shelf_h_ = 0
    this.place_rows_ = []
    this.places_ = new Map()
  }
  count() { return this.rows_.length }
  colours() { return this.colours_.length / 3 }
  ramps() { return this.ramps_.size }
  paints() { return this.paint_rows_.length / 8 }
  decals() { return this.decal_at_.size }
  placements() { return this.place_rows_.length / 16 }
  ramp_length() { return this.ramp_length_ }
  version() { return this.version_ }

  ramp_key(r) {
    return `${n(r.hue)}/${n(js_round(r.chroma * 100))}/${n(js_round(r.light * 100))}/${n(js_round(r.span * 100))}/${finish_ordinal(r.finish ?? 'matte')}/${this.ramp_length_}`
  }
  ramp_of(r) {
    const key = this.ramp_key(r)
    const found = this.ramps_.get(key)
    if (found !== undefined) return found
    const base = this.colours_.length / 3
    for (const c of ramp_colours({ hue: r.hue, chroma: r.chroma, light: r.light, span: r.span, finish: r.finish ?? 'matte' }, this.ramp_length_))
      for (let ch = 0; ch < 3; ch++) this.colours_.push(c[ch] & 255)
    this.ramps_.set(key, base)
    return base
  }
  ramp(role) { return this.ramp_of(role) }

  decal_of(d) {
    let h = 0x811c9dc5
    for (const b of d.texels) h = Math.imul(h ^ b, 0x01000193) >>> 0
    const key = `${d.width}/${d.height}/${h}`
    const found = this.decal_at_.get(key)
    if (found) return found
    const w = Math.min(kDecalAtlas, d.width)
    if (this.shelf_x_ + w > kDecalAtlas) this.shelf_x_ = 0, this.shelf_y_ += this.shelf_h_, this.shelf_h_ = 0
    while (this.shelf_y_ + d.height > this.atlas_rows_) {
      const grown = new Uint8Array(kDecalAtlas * this.atlas_rows_ * 2 * 4)
      grown.set(this.atlas_)
      this.atlas_ = grown
      this.atlas_rows_ *= 2
    }
    for (let y = 0; y < d.height; y++)
      this.atlas_.set(d.texels.subarray ? d.texels.subarray(y * d.width * 4, y * d.width * 4 + w * 4) : d.texels.slice(y * d.width * 4, y * d.width * 4 + w * 4), ((this.shelf_y_ + y) * kDecalAtlas + this.shelf_x_) * 4)
    const at = [this.shelf_x_, this.shelf_y_]
    this.shelf_x_ += w
    this.shelf_h_ = Math.max(this.shelf_h_, d.height)
    this.decal_at_.set(key, at)
    return at
  }

  place_of(sd) {
    const [ax, ay] = this.decal_of(sd.decal)
    const q = (v) => js_round(Math.max(0.0, Math.min(1.0, v)) * 65535) >>> 0
    const inks = []
    const list = sd.inks ?? []
    for (let i = 0; i < 4; i++) {
      const r = i < list.length ? list[i] : list.length ? list[0] : null
      inks.push(r ? this.ramp_of(r) >>> 0 : 0)
    }
    const rect = sd.rect ?? [0, 0, 1, 1]
    const row = [ax >>> 0, ay >>> 0, Math.min(kDecalAtlas, sd.decal.width) >>> 0, sd.decal.height >>> 0, q(rect[0]), q(rect[1]), q(rect[2]), q(rect[3]),
      inks[0], inks[1], inks[2], inks[3], (sd.flip_u ? 1 : 0) | (sd.flip_v ? 2 : 0), 0, 0, 0]
    const key = row.join(',')
    const found = this.places_.get(key)
    if (found !== undefined) return found
    const i = this.place_rows_.length / 16
    this.place_rows_.push(...row)
    this.places_.set(key, i)
    return i
  }

  paint_of_slot(p) {
    const x = p.look
    const pt = pattern_of(x)
    const screen = ord(SCREENS, p.screen, 'style')
    const reach = p.dither !== null && p.dither !== undefined ? Math.trunc(js_round(Math.max(0.0, Math.min(2.0, p.dither)) * 32)) + 1 : 0
    const sheen = ord(SHEENS, p.sheen, 'none')
    const place = p.decal ? this.place_of(p.decal) + 1 : 0
    const mirror = Math.trunc(Math.max(0.0, Math.min(15.0, js_round((p.mirror ?? 0) * 15))))
    const body = p.body_space ? 1 : 0
    const detail = wall_detail_bits(p.detail ?? null)
    const kind = ord(PATTERNS, pt.kind, 'none')
    const key = [this.ramp_key(x), kind, n(pt.freq), n(pt.angle), n(pt.width), n(pt.shift), p.ink ? this.ramp_key(p.ink) : '-', screen, reach, sheen, place, mirror, body, detail].join('|')
    const found = this.paints_.get(key)
    if (found !== undefined) return found
    const i = this.paint_rows_.length / 8
    const base = this.ramp_of(x) >>> 0
    const length = toU32(toI32(this.ramp_length_) | (finish_ordinal(x.finish ?? 'matte') << 8))
    const pattern = toU32(kind | (toI32(pt.freq) << 4) | (toI32(pt.angle) << 8) | (toI32(pt.width) << 12) | (detail << 16))
    const ink_base = p.ink ? this.ramp_of(p.ink) >>> 0 : 0
    this.paint_rows_.push(base, length, pattern, toU32(pt.shift + 8), ink_base, p.ink ? this.ramp_length_ >>> 0 : 0,
      toU32(screen | (reach << 8) | (body << 16) | (mirror << 17)), toU32(1 | (sheen << 1) | (place << 4)))
    this.paints_.set(key, i)
    return i
  }

  /** A layer's look: an array of up to 32 slot paints, null where nothing's painted. */
  add(paint) {
    if (paint.length > kLookSlots) throw new Error(paint.length + ' slots: at most 32.')
    const row = new Array(kLookSlots).fill(0)
    for (let s = 0; s < paint.length; s++) if (paint[s]) row[s] = (this.paint_of_slot(slot_paint(paint[s])) + 1) >>> 0
    const key = row.join(',')
    const found = this.looks_.get(key)
    if (found !== undefined) return found
    const index = this.rows_.length
    this.rows_.push(row)
    this.looks_.set(key, index)
    this.version_++
    return index
  }

  palette() {
    const count = Math.max(1, this.colours())
    const width = count <= kPaletteRow ? count : kPaletteRow
    const height = Math.trunc((count + kPaletteRow - 1) / kPaletteRow)
    const rgba = new Uint8Array(width * height * 4)
    for (let i = 0; i < this.colours(); i++) {
      for (let c = 0; c < 3; c++) rgba[i * 4 + c] = this.colours_[i * 3 + c]
      rgba[i * 4 + 3] = 255
    }
    return { width, height, rgba }
  }
  texture() {
    const width = kLooksPerRow * kLookTexels
    const height = Math.max(1, Math.trunc((this.count() + kLooksPerRow - 1) / kLooksPerRow))
    const data = new Uint32Array(width * height * 4)
    for (let i = 0; i < this.count(); i++) data.set(this.rows_[i], (Math.trunc(i / kLooksPerRow) * width + (i % kLooksPerRow) * kLookTexels) * 4)
    return { width, height, data }
  }
  paint_texture() {
    const count = Math.max(1, this.paints())
    const width = kPaintsPerRow * 2
    const height = Math.trunc((count + kPaintsPerRow - 1) / kPaintsPerRow)
    const data = new Uint32Array(width * height * 4)
    data.set(this.paint_rows_)
    return { width, height, data }
  }
  place_texture() {
    const count = Math.max(1, this.placements())
    const width = kPlacesPerRow * 4
    const height = Math.trunc((count + kPlacesPerRow - 1) / kPlacesPerRow)
    const data = new Uint32Array(width * height * 4)
    data.set(this.place_rows_)
    return { width, height, data }
  }
  decal_texture() {
    const width = kDecalAtlas
    const height = Math.max(1, this.shelf_y_ + this.shelf_h_)
    return { width, height, rgba: this.atlas_.slice(0, kDecalAtlas * height * 4) }
  }
  /** LookTextures: { palette, decals, paints, looks, places }. */
  textures() {
    return { palette: this.palette(), decals: this.decal_texture(), paints: this.paint_texture(), looks: this.texture(), places: this.place_texture() }
  }
}
