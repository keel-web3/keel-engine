// Ports native/gpu/src/mesh_pass.cpp, mesh_pass_project.cpp and include/keel/gpu/mesh_pass.hpp: keel::gpu::MeshPass, drawMeshes
// (@keel-engine/bake draw-mesh.ts) and its bloom on the JS Gfx, step for step, with the live GLSL ES texts (gles_text.js) on every
// backend. Every number is made by the same double arithmetic and rounded to a float (Math.fround) where C++ rounds it.
//
// Data, as C++'s structs (bn-conventions): LookMesh { positions, normals, attrs, bodies, indices, facade } (arrays or typed arrays),
// LookSet { palette: { width, height, rgba }, paints: { width, height, data }, looks, places?, decals? }, MeshDraw, MeshStyle,
// MeshTarget, Projection (clip a Float32Array(16)), PixelView, ParticleCamera, ParticleFrame.
// A MeshView is a PixelView or a Projection (one with `clip`); a Shot an OrthoShot or a PerspShot (one with `eye`).
// read() returns a Promise of the bytes (gfx.js).

import { use_sampled, use_colour_target, use_depth_target } from './gfx.js'
import { gles_mesh_shader } from './gles_text.js'

// ---------------------------------------------------------------- mesh_pass.hpp constants

export const kDepthRange = 140  // project.ts DEPTH_RANGE
export const kNear = 0.05       // project.ts NEAR
export const kVolumeFloats = 10
export const VolumeKind = Object.freeze({ smoke: 0, fire: 1, dust: 2, energy: 3, glow: 4 })
export const detail = Object.freeze({
  kMeshSlots: 32, kMeshLights: 16, kBloomReach: 6, kBloomTile: 16, kBloomReduce: 4,
  kCurveSamples: 32, kMaxStyles: 256, kStyleWidth: 32 + 4, kSpriteCell: 8, kStateWidth: 1024, kPaletteRow: 4096, kFlowPeriod: 4096,
})
const { kMeshSlots, kMeshLights, kBloomReach, kBloomTile, kBloomReduce } = detail

const kVertexFloats = 14  // position 3, normal 3, attr 4, body 3, facade 1
const kInf = Infinity
const f32 = Math.fround
/** JavaScript's Math.round as C++ writes it (half up, toward +infinity). */
const js_round = (v) => Math.floor(v + 0.5)
const empty_bounds = () => [kInf, kInf, kInf, -kInf, -kInf, -kInf]

// ---------------------------------------------------------------- mesh_pass_project.cpp (project.ts, view.ts, filters.ts)

const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
function norm(v) {
  let l = Math.hypot(v[0], v[1], v[2])
  if (!(l !== 0)) l = 1
  return [v[0] / l, v[1] / l, v[2] / l]
}
const is_persp_shot = (shot) => shot.eye !== undefined

function axes_of(shot) {
  if (!is_persp_shot(shot)) {
    const yaw = shot.yaw ?? 0, pitch = shot.pitch ?? 0
    const cy = Math.cos(yaw), sy = Math.sin(yaw), cp = Math.cos(pitch), sp = Math.sin(pitch)
    const forward = [sy * cp, -sp, cy * cp]
    const right = [cy, 0, -sy]
    return { right, up: cross(forward, right), forward }
  }
  const target = shot.target ?? [0, 0, 1]
  const delta = [target[0] - shot.eye[0], target[1] - shot.eye[1], target[2] - shot.eye[2]]
  const forward = Math.hypot(delta[0], delta[1], delta[2]) > 1e-12 ? norm(delta) : [0, 0, 1]
  const reference_up = Math.hypot(forward[0], forward[2]) < 1e-8 ? [0, 0, 1] : [0, 1, 0]
  const right = norm(cross(reference_up, forward))
  return { right, up: cross(forward, right), forward }
}

/** Projection::project: picture pixels (x right, y down from the top-left) and the contract depth 0..1. */
export function project(P, p) {
  const d = [p[0] - P.origin[0], p[1] - P.origin[1], p[2] - P.origin[2]]
  const fd = dot(d, P.forward)
  const depth = Math.max(0, Math.min(1, 0.5 + fd / P.depth_range))
  const w = P.width, h = P.height
  if (!P.persp) return [w / 2 + dot(d, P.right) * P.k, h / 2 - dot(d, P.up) * P.k, depth]
  const z = Math.max(1e-4, fd)
  return [w / 2 + (dot(d, P.right) / (z * P.tan_half_fov * (w / h))) * (w / 2), h / 2 - (dot(d, P.up) / (z * P.tan_half_fov)) * (h / 2), depth]
}

export function shot_of_view(view) {
  return { center: view.center ?? [0, 0, 0], yaw: view.yaw ?? 0, pitch: view.pitch ?? 0.6, k: view.pixels_per_metre ?? 24 }
}

/** project.ts Projection: a shot resolved for a W x H picture. `focal` and the clip planes' near and far are null for none. */
export function projection_of(shot, width, height, far = kDepthRange, focal = null, clip = {}) {
  const a = axes_of(shot)
  const persp = is_persp_shot(shot)
  const origin = persp ? shot.eye : (shot.center ?? [0, 0, 0])
  const target = shot.target ?? [0, 0, 1]
  const dist = persp ? (focal != null ? focal : Math.max(1, Math.hypot(target[0] - shot.eye[0], target[1] - shot.eye[1], target[2] - shot.eye[2]))) : 0
  const tan = persp ? Math.tan((shot.fov ?? 1) / 2) : 0
  const k = persp ? height / 2 / (tan * dist) : (shot.k ?? 1)
  const m = new Float32Array(16)
  const cnear = clip.near ?? null, cfar = clip.far ?? null
  if (!persp) {
    const sx = (2 * k) / width, sy = (2 * k) / height, sz = 2 / (cfar != null ? cfar : far)
    for (let c = 0; c < 3; c++) {
      m[c * 4] = a.right[c] * sx
      m[c * 4 + 1] = a.up[c] * sy
      m[c * 4 + 2] = a.forward[c] * sz
      m[c * 4 + 3] = 0
    }
    m[12] = -dot(origin, a.right) * sx
    m[13] = -dot(origin, a.up) * sy
    m[14] = -dot(origin, a.forward) * sz
    m[15] = 1
  } else {
    const aspect = width / height
    const fx = 1 / (tan * aspect), fy = 1 / tan
    const near = cnear != null ? cnear : kNear, hw = cfar != null ? cfar : far
    const fz = (hw + near) / (hw - near), fw = (-2 * hw * near) / (hw - near)
    for (let c = 0; c < 3; c++) {
      m[c * 4] = a.right[c] * fx
      m[c * 4 + 1] = a.up[c] * fy
      m[c * 4 + 2] = a.forward[c] * fz
      m[c * 4 + 3] = a.forward[c]
    }
    m[12] = -dot(origin, a.right) * fx
    m[13] = -dot(origin, a.up) * fy
    m[14] = -dot(origin, a.forward) * fz + fw
    m[15] = -dot(origin, a.forward)
  }
  return {
    persp, origin: [...origin], right: a.right, up: a.up, forward: a.forward, clip: m, depth_range: far,
    clip_near: cnear != null && persp ? cnear : null, clip_far: cfar, k, tan_half_fov: tan, width, height,
  }
}

/** The engine's default sun over the viewer's left shoulder (project.ts defaultMeshSun). */
export function default_mesh_sun(view, yaw = null) {
  const y = yaw != null ? yaw : Math.atan2(view.forward[0], view.forward[2])
  return [view.right[0] * -0.5 - Math.sin(y) * 0.45, 0.75, view.right[2] * -0.5 - Math.cos(y) * 0.45]
}

/** "soft", "toon", "comic", "ghost" or "wraith" (filters.ts FILTERS); null for an unknown name. */
export function filter_named(name) {
  const cel = (bands, terminator, hardness, specular, rim, rim_width, floor, fill, ink, ink_entry) => ({ kind: 'cel', cel: { bands, terminator, hardness, specular, rim, rim_width, floor, fill, ink, ink_entry }, ghost: {} })
  const ghost = (body, edge, drain, entry, glitch, rate, ink, ink_entry) => ({ kind: 'ghost', cel: {}, ghost: { body, edge, drain, entry, glitch, rate, ink, ink_entry } })
  switch (name) {
    case 'soft': return cel(4, 0.46, 0.55, 0.4, 0.6, null, 0.18, null, 1, null)
    case 'toon': return cel(3, 0.5, 1, 0.8, 1, null, 0.26, null, 2, null)
    case 'comic': return cel(2, 0.54, 1, 1.2, 1.4, 0.45, 0.36, null, 3, null)
    case 'ghost': return ghost(0.3, 1, 0.8, null, 2, 0.7, 1, null)
    case 'wraith': return ghost(0.14, 0.8, 1, null, 3, 1.2, 1, null)
    default: return null
  }
}

// ---------------------------------------------------------------- draw-bounds.ts

function transformed_bounds(b, m, offset) {
  const out = empty_bounds()
  const x = (b[0] + b[3]) * 0.5, y = (b[1] + b[4]) * 0.5, z = (b[2] + b[5]) * 0.5
  const hx = (b[3] - b[0]) * 0.5, hy = (b[4] - b[1]) * 0.5, hz = (b[5] - b[2]) * 0.5
  for (let a = 0; a < 3; a++) {
    const i = offset + a
    const center = m[i] * x + m[i + 4] * y + m[i + 8] * z + m[i + 12]
    const radius = Math.abs(m[i]) * hx + Math.abs(m[i + 4]) * hy + Math.abs(m[i + 8]) * hz
    out[a] = center - radius
    out[a + 3] = center + radius
  }
  return out
}

function posed_bounds(parts, matrices) {
  const result = empty_bounds()
  // (std::map: parts in ascending id order.)
  for (const [id, b] of parts) {
    if (id * 16 + 16 > matrices.length) continue
    const p = transformed_bounds(b, matrices, id * 16)
    for (let a = 0; a < 3; a++) result[a] = Math.min(result[a], p[a]), (result[a + 3] = Math.max(result[a + 3], p[a + 3]))
  }
  return result
}

// ---------------------------------------------------------------- cull.ts

function frustum_of(p) {
  const m = p.clip
  const out = new Float32Array(24)
  const row = (r) => [m[r], m[4 + r], m[8 + r], m[12 + r]]
  const X = row(0), Y = row(1), Z = row(2), Wr = row(3)
  const set = (i, a, b, c, d) => {
    let l = Math.hypot(a, b, c)
    if (!(l !== 0)) l = 1
    out[i * 4] = a / l, out[i * 4 + 1] = b / l, out[i * 4 + 2] = c / l, out[i * 4 + 3] = d / l
  }
  set(0, Wr[0] + X[0], Wr[1] + X[1], Wr[2] + X[2], Wr[3] + X[3])
  set(1, Wr[0] - X[0], Wr[1] - X[1], Wr[2] - X[2], Wr[3] - X[3])
  set(2, Wr[0] + Y[0], Wr[1] + Y[1], Wr[2] + Y[2], Wr[3] + Y[3])
  set(3, Wr[0] - Y[0], Wr[1] - Y[1], Wr[2] - Y[2], Wr[3] - Y[3])
  set(4, Wr[0] + Z[0], Wr[1] + Z[1], Wr[2] + Z[2], Wr[3] + Z[3])
  set(5, Wr[0] - Z[0], Wr[1] - Z[1], Wr[2] - Z[2], Wr[3] - Z[3])
  return out
}

function visible(planes, lo, hi, m, pad) {
  const x = (lo[0] + hi[0]) * 0.5, y = (lo[1] + hi[1]) * 0.5, z = (lo[2] + hi[2]) * 0.5
  const hx = (hi[0] - lo[0]) * 0.5, hy = (hi[1] - lo[1]) * 0.5, hz = (hi[2] - lo[2]) * 0.5
  const cx = m[0] * x + m[4] * y + m[8] * z + m[12]
  const cy = m[1] * x + m[5] * y + m[9] * z + m[13]
  const cz = m[2] * x + m[6] * y + m[10] * z + m[14]
  for (let p = 0; p < 6; p++) {
    const a = planes[p * 4], b = planes[p * 4 + 1], cc = planes[p * 4 + 2], d = planes[p * 4 + 3] + pad
    const radius = Math.abs(a * m[0] + b * m[1] + cc * m[2]) * hx + Math.abs(a * m[4] + b * m[5] + cc * m[6]) * hy + Math.abs(a * m[8] + b * m[9] + cc * m[10]) * hz
    const margin = 1e-6 * (1 + Math.abs(cx) + Math.abs(cy) + Math.abs(cz) + radius)
    if (a * cx + b * cy + cc * cz + d + radius < -margin) return false
  }
  return true
}

// ---------------------------------------------------------------- mesh-lod.ts

function projected_mesh_error(view, lo, hi, model, error) {
  if (!(error >= 0) || !Number.isFinite(error)) return kInf
  const range = (axis) => {
    let center = 0, radius = 0, scale2 = 0
    for (let i = 0; i < 3; i++) {
      const a = axis[0] * model[i * 4] + axis[1] * model[i * 4 + 1] + axis[2] * model[i * 4 + 2]
      center += a * (lo[i] + hi[i]) * 0.5
      radius += Math.abs(a) * (hi[i] - lo[i]) * 0.5
      scale2 += a * a
      center += axis[i] * (model[12 + i] - view.origin[i])
    }
    return { min: center - radius, max: Math.abs(center) + radius, error: error * Math.sqrt(scale2) }
  }
  const x = range(view.right), y = range(view.up)
  if (!view.persp) return view.k * Math.max(x.error, y.error)
  const z = range(view.forward)
  if (z.min - z.error <= (view.clip_near != null ? view.clip_near : 0.05)) return kInf
  const focal = view.height / (2 * view.tan_half_fov)
  return (focal * Math.max(x.error + (x.max * z.error) / z.min, y.error + (y.max * z.error) / z.min)) / (z.min - z.error)
}

// ---------------------------------------------------------------- screen-bounds.ts (GL's bottom-left pixels)

function screen_bounds(view, lo, hi, model, pad) {
  let left = kInf, bottom = kInf, right = -kInf, top = -kInf
  const clip = view.clip
  for (let c = 0; c < 8; c++) {
    const x = (c & 1 ? hi : lo)[0], y = (c & 2 ? hi : lo)[1], z = (c & 4 ? hi : lo)[2]
    const wx = model[0] * x + model[4] * y + model[8] * z + model[12]
    const wy = model[1] * x + model[5] * y + model[9] * z + model[13]
    const wz = model[2] * x + model[6] * y + model[10] * z + model[14]
    const w = clip[3] * wx + clip[7] * wy + clip[11] * wz + clip[15]
    if (!(w > 1e-6)) return [0, 0, view.width, view.height]
    const px = (((clip[0] * wx + clip[4] * wy + clip[8] * wz + clip[12]) / w) * 0.5 + 0.5) * view.width
    const py = (((clip[1] * wx + clip[5] * wy + clip[9] * wz + clip[13]) / w) * 0.5 + 0.5) * view.height
    left = Math.min(left, px), right = Math.max(right, px), bottom = Math.min(bottom, py), top = Math.max(top, py)
  }
  const W = view.width, H = view.height
  left = Math.max(0, Math.min(W, Math.floor(left - pad)))
  bottom = Math.max(0, Math.min(H, Math.floor(bottom - pad)))
  right = Math.max(left, Math.min(W, Math.ceil(right + pad)))
  top = Math.max(bottom, Math.min(H, Math.ceil(top + pad)))
  return [Math.trunc(left), Math.trunc(bottom), Math.trunc(right - left), Math.trunc(top - bottom)]
}

// ---------------------------------------------------------------- shadow-view.ts

function shadow_view(receivers, candidates, sun, size, cull) {
  if (receivers.length === 0) return null
  let length = Math.hypot(sun[0], sun[1], sun[2])
  if (!(length !== 0)) length = 1
  const f = [-sun[0] / length, -sun[1] / length, -sun[2] / length]
  if (f[0] === 0 && f[1] === 0 && f[2] === 0) return null
  const up = [0, Math.abs(f[1]) > 0.95 ? 0 : 1, Math.abs(f[1]) > 0.95 ? 1 : 0]
  const r = [f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]]
  const rl = Math.hypot(r[0], r[1], r[2])
  for (let i = 0; i < 3; i++) r[i] /= rl
  const u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]
  const axes = [r, u, f]
  const projected = (it) => {
    const out = [0, 0, 0, 0, 0, 0]
    const b = it.bounds, m = it.matrix
    for (let a = 0; a < 3; a++) {
      const axis = axes[a]
      let center = 0, radius = 0
      for (let j = 0; j < 3; j++) {
        const v = axis[0] * m[j * 4] + axis[1] * m[j * 4 + 1] + axis[2] * m[j * 4 + 2]
        center += v * (b[j] + b[j + 3]) * 0.5 + axis[j] * m[12 + j]
        radius += Math.abs(v) * (b[j + 3] - b[j]) * 0.5
      }
      out[a] = center - radius, (out[a + 3] = center + radius)
    }
    return out
  }
  const lo = [kInf, kInf, kInf], hi = [-kInf, -kInf, -kInf]
  for (const rcv of receivers) {
    const b = projected(rcv)
    for (let a = 0; a < 3; a++) lo[a] = Math.min(lo[a], b[a]), (hi[a] = Math.max(hi[a], b[a + 3]))
  }
  for (let a = 0; a < 3; a++) if (!Number.isFinite(lo[a]) || !Number.isFinite(hi[a])) return null
  const pad = 0.25, px = (hi[0] - lo[0] + 2 * pad) / Math.max(1, size - 2) + pad, py = (hi[1] - lo[1] + 2 * pad) / Math.max(1, size - 2) + pad
  const casters = []
  let front = lo[2]
  for (let i = 0; i < candidates.length; i++) {
    const b = projected(candidates[i])
    const overlaps = b[3] >= lo[0] - px && b[0] <= hi[0] + px && b[4] >= lo[1] - py && b[1] <= hi[1] + py && b[2] <= hi[2] + pad
    if (overlaps) casters.push(i), (front = Math.min(front, b[2]))
  }
  if (!cull) {
    casters.length = 0
    for (let i = 0; i < candidates.length; i++) casters.push(i)
  }
  const sx = 2 / Math.max(0.5, hi[0] - lo[0] + 2 * px), sy = 2 / Math.max(0.5, hi[1] - lo[1] + 2 * py), sz = 1 / Math.max(0.5, hi[2] - front + 2 * pad)
  const cx = (lo[0] + hi[0]) * 0.5, cy = (lo[1] + hi[1]) * 0.5
  const matrix = Float32Array.of(r[0] * sx, u[0] * sy, f[0] * sz, 0, r[1] * sx, u[1] * sy, f[1] * sz, 0, r[2] * sx, u[2] * sy, f[2] * sz, 0, -cx * sx, -cy * sy, -(front - pad) * sz, 1)
  return { matrix, casters }
}

// ---------------------------------------------------------------- filters.ts filterUniforms

const kFilterOff = { kind: 0, a: [0, 0.5, 1, 0], b: [0, 1, -1, 0], c: [0, 0, 0, 0] }
const fclamp = (v, lo, hi) => (Number.isFinite(v) ? Math.max(lo, Math.min(hi, v)) : lo)
const or = (v, d) => (v == null ? d : v)
const entry_of = (v) => js_round(fclamp(or(v, -1), -1, 65535))

function filter_uniforms(filter) {
  if (!filter) return kFilterOff
  if (filter.kind === 'ghost') {
    const g = filter.ghost ?? {}
    return {
      kind: 2,
      a: [fclamp(or(g.body, 0.3), 0, 1), fclamp(or(g.edge, 1), 0, 1), fclamp(or(g.drain, 0.8), 0, 1), entry_of(g.entry)],
      b: [0, js_round(fclamp(or(g.ink, 1), 1, 4)), entry_of(g.ink_entry), 0],
      c: [fclamp(or(g.glitch, 2), 0, 16), fclamp(or(g.rate, 0.7), 0, 8), 0, 0],
    }
  }
  const c = filter.cel ?? {}
  const bands = js_round(fclamp(or(c.bands, 3), 2, 8))
  const hardness = fclamp(or(c.hardness, 1), 0, 1)
  return {
    kind: 1,
    a: [bands, fclamp(or(c.terminator, 0.5), 0.05, 0.95), 1 - hardness, fclamp(or(c.specular, 0.8), 0, 8)],
    b: [fclamp(or(c.rim, 1), 0, 8), js_round(fclamp(or(c.ink, 1), 1, 4)), entry_of(c.ink_entry), fclamp(or(c.rim_width, 0.38), 0, 1)],
    c: [fclamp(or(c.floor, 0.26), 0, 0.9), fclamp(or(c.fill, 0), 0, 1), 0, 0],
  }
}

// ---------------------------------------------------------------- bloom.ts hasBloom

function has_bloom(row) {
  const n = Math.min(row.length, kMeshSlots * 4)
  for (let i = 3; i < n; i += 4) if (js_round(row[i] * 255) > 0) return true
  return false
}

// ---------------------------------------------------------------- @keel-engine/particles palette.ts particleSpriteAtlas

function particle_sprite_atlas() {
  const rows = [
    ['...9....', '...9....', '..797...', '99999997', '..797...', '...9....', '...7....', '........'],
    ['..6778..', '.678998.', '56789987', '56788876', '45677765', '34566654', '.345554.', '..3443..'],
    ['...8....', '...9....', '..899...', '..8998..', '.789987.', '.689986.', '..6886..', '...55...'],
    ['...7....', '...8....', '..787...', '..898...', '.78998..', '.68886..', '..565...', '........'],
    ['......78', '....6897', '...6886.', '..5786..', '.5775...', '.565....', '.44.....', '3.......'],
  ]
  const C = detail.kSpriteCell, width = 6 * C
  const data = new Uint8Array(width * C)
  for (let c = 1; c < 6; c++)
    for (let y = 0; y < C; y++)
      for (let x = 0; x < C; x++) {
        const ch = rows[c - 1][y][x]
        if (ch !== '.') data[y * width + c * C + x] = js_round(((ch.charCodeAt(0) - 48) / 9) * 255)
      }
  return data
}

// ---------------------------------------------------------------- a WebGL program's uniforms, as std140 blocks

class Uniforms {
  constructor(v, f) {
    this.vs = gles_mesh_shader(v)
    this.fs = gles_mesh_shader(f)
    this.vblock = new DataView(new ArrayBuffer(this.vs ? this.vs.block_size : 0))
    this.fblock = new DataView(new ArrayBuffer(this.fs ? this.fs.block_size : 0))
    this.locs = new Map()
  }
  static find(s, name) {
    if (!s) return null
    for (const f of s.fields) if (f.name === name) return f
    return null
  }
  loc(name) {
    let l = this.locs.get(name)
    if (!l) this.locs.set(name, (l = { v: Uniforms.find(this.vs, name), f: Uniforms.find(this.fs, name) }))
    return l
  }
  sampler(name, vertex) {
    const s = vertex ? this.vs : this.fs
    return s ? s.samplers.indexOf(name) : -1
  }
  write(l, element, component, value, int) {
    const put = (f, block) => {
      if (!f) return
      if (f.count ? element >= f.count : element > 0) return
      const at = f.offset + element * f.stride + component * 4
      if (int) block.setInt32(at, value, true)
      else block.setFloat32(at, value, true)
    }
    put(l.v, this.vblock)
    put(l.f, this.fblock)
  }
  // gl.uniform*: floats go as floats (rounded from the double), ints as ints.
  f(l, v) { for (let i = 0; i < v.length; i++) this.write(l, 0, i, v[i], false) }
  i(l, v) { for (let k = 0; k < v.length; k++) this.write(l, 0, k, v[k] | 0, true) }
  mat4(l, m) { for (let c = 0; c < 16; c++) this.write(l, 0, c, m[c], false) }
  fv(l, width, v, count) {
    for (let e = 0; e < count; e++) for (let c = 0; c < width; c++) this.write(l, e, c, v[e * width + c], false)
  }
  iv(l, width, v, count) {
    for (let e = 0; e < count; e++) for (let c = 0; c < width; c++) this.write(l, e, c, v[e * width + c] | 0, true)
  }
  push(gfx) {
    if (this.vblock.byteLength && this.vs.fields.length) gfx.set_uniforms('vertex', this.vblock)
    if (this.fblock.byteLength && this.fs.fields.length) gfx.set_uniforms('fragment', this.fblock)
  }
}

// ---------------------------------------------------------------- MeshDraw and MeshStyle defaults

function mesh_draw(d) {
  return {
    mesh: d.mesh ?? -1, lod: d.lod ?? null, matrix: d.matrix ?? Float32Array.of(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1), look: d.look ?? 0,
    anchor: d.anchor ?? null, parts: d.parts ?? EMPTY, glow: d.glow ?? EMPTY, bloom: d.bloom ?? EMPTY, owner: d.owner ?? 0, seam: d.seam ?? 0, chunk: d.chunk ?? 1,
    light: d.light ?? 1, flash: d.flash ?? 0, fade: d.fade ?? 1, wipe: d.wipe ?? null, range: d.range ?? null, snow: d.snow ?? 1,
    fade_invert: d.fade_invert ?? false, marked: d.marked ?? false, source: d,
  }
}
const EMPTY = Object.freeze([])

// ---------------------------------------------------------------- MeshPass

export class MeshPass {
  /** Builds the pipelines lazily per target format. */
  constructor(gfx) {
    const g = (this.g_ = new Gpu(gfx))
    this.stats_ = { meshes: 0, drawn: 0, culled: 0, triangles: 0, bloom_pixels: 0, reduced: 0, shadow_drawn: 0, shadow_triangles: 0 }
    g.nearest = gfx.create_sampler({ filter: 'nearest', wrap: 'clamp' })
    g.linear = gfx.create_sampler({ filter: 'linear', wrap: 'clamp' })
    g.dummy_float = g.texture('rgba32f', 4, 1, use_sampled)
    g.dummy_array = g.texture('rgba8', 1, 1, use_sampled, 1, true)
    g.dummy_r8 = g.texture('rgba8', 1, 1, use_sampled)
    const quad = Float32Array.of(0, 0, 1, 0, 0, 1, 1, 1)
    g.corners = g.vertex_buffer(quad.byteLength)
    const atlas = particle_sprite_atlas()
    g.sprites = g.texture('r8', 6 * detail.kSpriteCell, detail.kSpriteCell, use_sampled)
    g.upload([
      { texture: g.dummy_float, data: new Float32Array(16), w: 4, h: 1 },
      { texture: g.dummy_r8, data: new Uint8Array(4), w: 1, h: 1 },
      { texture: g.dummy_array, data: new Uint8Array(4), w: 1, h: 1 },
      { buffer: g.corners, data: quad },
      { texture: g.sprites, data: atlas, w: 6 * detail.kSpriteCell, h: detail.kSpriteCell },
    ])
  }

  destroy() {
    const g = this.g_
    const gfx = g.gfx
    for (const m of g.meshes) gfx.destroy(m.vertices), gfx.destroy(m.indices)
    for (const t of [g.palette, g.looks, g.paints, g.places, g.decals, g.dummy_float, g.dummy_array, g.dummy_r8, g.smap, g.wx_map, g.own_depth, g.bloom_table]) gfx.destroy(t)
    for (const b of g.gbuffers) for (const t of [b.ga, b.gb, b.gc, b.gd, b.depth]) gfx.destroy(t)
    for (const b of g.bloom_targets) for (const t of [b.emission, b.mask, b.reduced, b.best, b.energy]) gfx.destroy(t)
    for (const p of g.poses) gfx.destroy(p[0])
    for (const t of [...g.particle_state, g.particle_styles, g.particle_palette, g.sprites, g.pic_colour, g.pic_depth]) gfx.destroy(t)
    for (const b of [g.corners, g.volume_buffer, g.sprite_buffer]) gfx.destroy(b)
    for (const p of [g.shadow_pipe, g.gbuffer_pipe, g.emission_pipe, g.reduce_pipe, g.mask_pipe, g.horizontal_pipe]) gfx.destroy(p)
    for (const t of g.target_pipes) for (const p of [t.paint, t.bloom, t.cached, t.vertical, t.volume, t.particle, t.sprite]) gfx.destroy(p)
    for (const p of g.programs.values()) gfx.destroy(p)
    gfx.destroy(g.nearest)
    gfx.destroy(g.linear)
  }

  mesh_id(key) {
    const id = this.g_.keys.get(key)
    return id === undefined ? -1 : id
  }

  remove_mesh(key) {
    const g = this.g_
    const id = g.keys.get(key)
    if (id === undefined) return
    const m = g.meshes[id]
    g.gfx.destroy(m.vertices)
    g.gfx.destroy(m.indices)
    g.meshes[id] = empty_mesh()
    g.free_ids.push(id)
    g.keys.delete(key)
    this.stats_.meshes = g.keys.size
  }

  /** setMesh: keep a mesh on the GPU under a key (an empty mesh removes it). Its id, or -1. */
  set_mesh(key, mesh) {
    const g = this.g_
    const had = this.mesh_id(key)
    if (had >= 0) {
      const m = g.meshes[had]
      g.gfx.destroy(m.vertices)
      g.gfx.destroy(m.indices)
      g.meshes[had] = empty_mesh()
    }
    const positions = mesh.positions ?? EMPTY, normals = mesh.normals ?? EMPTY, attrs = mesh.attrs ?? EMPTY, bodies = mesh.bodies ?? EMPTY, facade = mesh.facade ?? EMPTY
    const indices = mesh.indices ?? EMPTY
    const n = Math.floor(positions.length / 3)
    if (!n || indices.length === 0) {
      if (had >= 0) g.free_ids.push(had), g.keys.delete(key)
      this.stats_.meshes = g.keys.size
      return -1
    }
    const m = empty_mesh()
    const v = new Float32Array(n * kVertexFloats)
    for (let a = 0; a < 3; a++) m.lo[a] = kInf, (m.hi[a] = -kInf)
    for (let i = 0; i < n; i++) {
      const o = i * kVertexFloats
      for (let a = 0; a < 3; a++) {
        v[o + a] = positions[i * 3 + a]
        v[o + 3 + a] = i * 3 + a < normals.length ? normals[i * 3 + a] : 0
        v[o + 10 + a] = i * 3 + a < bodies.length ? bodies[i * 3 + a] : 0
        const q = f32(positions[i * 3 + a])
        if (q < m.lo[a]) m.lo[a] = q
        if (q > m.hi[a]) m.hi[a] = q
      }
      for (let a = 0; a < 4; a++) v[o + 6 + a] = i * 4 + a < attrs.length ? attrs[i * 4 + a] : 0
      v[o + 13] = facade.length === 0 ? -1 : facade[i]
      // (draw-bounds.ts partBounds: rest bounds per part, by the attr's rounded part id.)
      const id = js_round(v[o + 9])
      let bounds = m.parts.get(id)
      if (!bounds) m.parts.set(id, (bounds = empty_bounds()))
      for (let a = 0; a < 3; a++) {
        const p = f32(positions[i * 3 + a])
        bounds[a] = Math.min(bounds[a], p), (bounds[a + 3] = Math.max(bounds[a + 3], p))
      }
    }
    // (std::map iterates by id.)
    m.parts = new Map([...m.parts.entries()].sort((x, y) => x[0] - y[0]))
    m.bounds = [m.lo[0], m.lo[1], m.lo[2], m.hi[0], m.hi[1], m.hi[2]]
    m.count = indices.length
    const idx = indices instanceof Uint32Array ? indices : Uint32Array.from(indices)
    m.vertices = g.vertex_buffer(v.byteLength)
    m.indices = g.vertex_buffer(idx.byteLength, 'index')
    g.upload([{ buffer: m.vertices, data: v }, { buffer: m.indices, data: idx }])
    m.live = true
    let id = had
    if (id < 0) {
      if (g.free_ids.length) id = g.free_ids.pop()
      else id = g.meshes.length, g.meshes.push(empty_mesh())
      g.keys.set(key, id)
    }
    g.meshes[id] = m
    this.stats_.meshes = g.keys.size
    return id
  }

  /** setLooks: the look table's textures. */
  set_looks(L) {
    const g = this.g_
    for (const t of ['palette', 'looks', 'paints', 'places', 'decals']) g.gfx.destroy(g[t]), (g[t] = null)
    const places_w = L.places ? L.places.width : 4, places_h = L.places ? L.places.height : 1
    const places = L.places ? L.places.data : new Uint32Array(16)
    const decals_w = L.decals ? L.decals.width : 1, decals_h = L.decals ? L.decals.height : 1
    const decals = L.decals ? L.decals.rgba : new Uint8Array(4)
    g.palette = g.texture('rgba8', L.palette.width, L.palette.height, use_sampled)
    g.looks = g.texture('rgba32ui', L.looks.width, L.looks.height, use_sampled)
    g.paints = g.texture('rgba32ui', L.paints.width, L.paints.height, use_sampled)
    g.places = g.texture('rgba32ui', places_w, places_h, use_sampled)
    g.decals = g.texture('rgba8', decals_w, decals_h, use_sampled)
    const u32 = (d) => (d instanceof Uint32Array ? d : Uint32Array.from(d))
    const u8 = (d) => (d instanceof Uint8Array ? d : Uint8Array.from(d))
    g.upload([
      { texture: g.palette, data: u8(L.palette.rgba), w: L.palette.width, h: L.palette.height },
      { texture: g.looks, data: u32(L.looks.data), w: L.looks.width, h: L.looks.height },
      { texture: g.paints, data: u32(L.paints.data), w: L.paints.width, h: L.paints.height },
      { texture: g.places, data: u32(places), w: places_w, h: places_h },
      { texture: g.decals, data: u8(decals), w: decals_w, h: decals_h },
    ])
  }

  /** drawMeshes. Records its uploads and render passes into the open frame, outside any render pass. False when it can't draw. */
  draw(target, view, input_draws, style = {}) {
    const g = this.g_
    const stats_ = this.stats_
    const W = target.width, H = target.height
    if (!target.colour || W < 1 || H < 1) return false
    if (!g.fixed_pipelines()) return false
    const gfx = g.gfx
    const bottom_up = !!target.bottom_up || gfx.bottom_up()
    const tp = g.target_pipelines(target.format ?? 'rgba8', target.depth ? (target.depth_format ?? 'depth32f') : 'depth32f')
    if (!tp) return false
    if (!g.palette || !g.looks || !g.paints) {
      console.error('keel mesh pass: set_looks first.')
      return false
    }
    const input = input_draws.map(mesh_draw)
    let view_yaw = 0
    const proj = projection_for(view, W, H, (y) => (view_yaw = y))
    const persp = proj.persp
    const mesh_of = (id) => (id < 0 || id >= g.meshes.length || !g.meshes[id].live ? null : g.meshes[id])
    const posed = new Map()
    const bounds_for = (d) => {
      const m = mesh_of(d.mesh)
      if (d.parts.length < 16) return { lo: m.lo, hi: m.hi, bounds: m.bounds }
      const found = posed.get(d)
      if (found) return found
      const b = posed_bounds(m.parts, d.parts)
      const box = { lo: [b[0], b[1], b[2]], hi: [b[3], b[4], b[5]], bounds: b }
      posed.set(d, box)
      return box
    }
    const submitted = [], shown = []
    for (const d of input) {
      const m = mesh_of(d.mesh)
      if (m && m.count > 0 && d.fade > 0 && (d.range ? d.range[1] : 1) > 0) submitted.push(d)
    }
    const style_cull = style.cull ?? true
    if (style_cull) {
      const planes = frustum_of(proj)
      for (const d of submitted) {
        const b = bounds_for(d)
        const M = d.matrix
        const pad = d.lod ? d.lod.error * Math.sqrt(M[0] * M[0] + M[1] * M[1] + M[2] * M[2] + M[4] * M[4] + M[5] * M[5] + M[6] * M[6] + M[8] * M[8] + M[9] * M[9] + M[10] * M[10]) : 0
        if (visible(planes, b.lo, b.hi, M, pad)) shown.push(d)
      }
    } else {
      shown.push(...submitted)
    }
    stats_.drawn = shown.length
    stats_.culled = input.length - shown.length
    stats_.reduced = 0
    const clear = style.clear ?? null, clear_alpha = style.clear_alpha ?? 1
    if (shown.length === 0) {
      stats_.triangles = stats_.shadow_triangles = 0
      stats_.shadow_drawn = stats_.bloom_pixels = 0
      if (clear) {
        const pd = { colours: [{ texture: target.colour, layer: 0, clear: true, clear_colour: [f32(clear[0]), f32(clear[1]), f32(clear[2]), f32(clear_alpha)] }] }
        if (target.depth) pd.depth = { texture: target.depth, clear: true, clear_depth: 1, store: true }
        gfx.begin_pass(pd)
        gfx.end_pass()
      }
      return true
    }
    // Level of detail: a draw's prebuilt replacement below a quarter pixel of projected error.
    const draws = shown.slice()
    const any_lod = shown.some((d) => d.lod)
    if ((style.lod ?? true) && any_lod) {
      for (let i = 0; i < shown.length; i++) {
        const d = shown[i]
        if (!d.lod || d.parts.length || d.range || !mesh_of(d.lod.mesh)) continue
        const m = mesh_of(d.mesh)
        if (!m || !(projected_mesh_error(proj, m.lo, m.hi, d.matrix, d.lod.error) < 0.25)) continue
        stats_.reduced++
        draws[i] = { ...d, mesh: d.lod.mesh }
      }
    }

    const screen = style.screen ?? 4, dither = style.dither ?? 0.9, outline = style.outline ?? 3
    const ambient = style.ambient ?? 0.16, gap = style.gap ?? 0.06
    const M = g.gbuffer(W, H)
    const right = proj.right, up = proj.up, forward = proj.forward, ctr = proj.origin
    const k = proj.k, range = proj.depth_range
    const s0 = style.sun ?? default_mesh_sun(proj, view_yaw)
    let sl = Math.hypot(s0[0], s0[1], s0[2])
    if (!(sl !== 0)) sl = 1
    // The sun's pass: the meshes as the sun sees them, depth only. (undefined: the default ShadowStyle; null: shadows off.)
    const sh = style.shadows === undefined ? {} : style.shadows
    const shadow_k = sh ? Math.max(0, Math.min(1, or(sh.strength, 0.75))) : 0
    const size = Math.trunc(Math.max(256, Math.min(4096, sh && sh.size != null ? sh.size : 1024)))
    let shadow = null
    if (shadow_k > 0) {
      const shown_boxes = [], submitted_boxes = []
      for (let i = 0; i < shown.length; i++) {
        const b = bounds_for(shown[i]).bounds
        if (sh.reach != null) {
          const m = shown[i].matrix
          let d2 = 0, r2 = 0
          for (let a = 0; a < 3; a++) {
            const c = m[12 + a] + (m[a] * (b[0] + b[3])) * 0.5 + (m[4 + a] * (b[1] + b[4])) * 0.5 + (m[8 + a] * (b[2] + b[5])) * 0.5 - proj.origin[a]
            d2 += c * c, (r2 += (b[a + 3] - b[a]) * (b[a + 3] - b[a]) * 0.25)
          }
          if (Math.sqrt(d2) - Math.sqrt(r2) > sh.reach) continue
        }
        shown_boxes.push({ draw: i, matrix: shown[i].matrix, bounds: b })
      }
      for (let i = 0; i < submitted.length; i++) submitted_boxes.push({ draw: i, matrix: submitted[i].matrix, bounds: bounds_for(submitted[i]).bounds })
      shadow = shadow_view(shown_boxes, submitted_boxes, s0, size, !sh || sh.cull !== false)
    }
    stats_.shadow_drawn = shadow ? shadow.casters.length : 0
    stats_.shadow_triangles = 0

    // ---- the frame's uploads, before any render pass: poses (one texture each), the bloom table, the weather map.
    const uploads = []
    const pose_tex = new Map()
    let pose_next = 0
    const pose_for = (d) => {
      const found = pose_tex.get(d.parts)
      if (found) return found
      const rows = Math.floor(d.parts.length / 16)
      if (pose_next >= g.poses.length) g.poses.push([null, 0])
      const slot = g.poses[pose_next++]
      if (!slot[0] || slot[1] < rows) {
        g.gfx.destroy(slot[0])
        slot[1] = Math.max(64, rows * 2)
        slot[0] = g.texture('rgba32f', 4, slot[1], use_sampled)
      }
      const data = d.parts instanceof Float32Array ? d.parts.subarray(0, rows * 16) : Float32Array.from(d.parts.slice(0, rows * 16))
      uploads.push({ texture: slot[0], data, w: 4, h: rows })
      pose_tex.set(d.parts, slot[0])
      return slot[0]
    }
    if (shadow) for (const c of shadow.casters) if (submitted[c].parts.length >= 16) pose_for(submitted[c])
    for (const d of draws) if (d.parts.length >= 16) pose_for(d)
    // (The bloom table: a row a draw, a texel a slot -- bloom.ts draw.)
    const reach = style.bloom ?? 3
    let blooming = false
    for (const d of draws) blooming = blooming || has_bloom(d.bloom)
    const nrows = draws.length
    if (reach > 0 && blooming) {
      const bloom_data = new Uint8Array(nrows * kMeshSlots * 4)
      for (let i = 0; i < nrows; i++) {
        const row = draws[i].bloom
        for (let s = 0; s < kMeshSlots && s * 4 + 3 < row.length; s++)
          for (let c = 0; c < 4; c++) bloom_data[(i * kMeshSlots + s) * 4 + c] = Math.max(0, Math.min(255, js_round(f32(row[s * 4 + c]) * 255)))
      }
      if (!g.bloom_table || g.bloom_rows < nrows) {
        g.gfx.destroy(g.bloom_table)
        g.bloom_rows = Math.max(nrows, 16)
        g.bloom_table = g.texture('rgba8', kMeshSlots, g.bloom_rows, use_sampled)
      }
      uploads.push({ texture: g.bloom_table, data: bloom_data, w: kMeshSlots, h: nrows })
    }
    const wx = style.weather ?? null
    if (wx && wx.map && (wx.map.data !== g.wx_key || (wx.map.version ?? 0) !== g.wx_version)) {
      if (!g.wx_map || g.wx_w !== wx.map.width || g.wx_h !== wx.map.height) {
        g.gfx.destroy(g.wx_map)
        g.wx_map = g.texture('rgba8', wx.map.width, wx.map.height, use_sampled)
        g.wx_w = wx.map.width, (g.wx_h = wx.map.height)
      }
      uploads.push({ texture: g.wx_map, data: wx.map.data, w: wx.map.width, h: wx.map.height })
      g.wx_key = wx.map.data, (g.wx_version = wx.map.version ?? 0)
    }
    g.upload(uploads)

    const bind_mesh = (m) => {
      gfx.bind_vertex_buffer(0, m.vertices)
      gfx.bind_index_buffer(m.indices)
    }
    const draw_range = (d, m) => {
      const off = d.range ? d.range[0] : 0, cnt = d.range ? d.range[1] : m.count
      const count = Math.max(0, Math.min(cnt, m.count - off))
      if (count > 0) gfx.draw_indexed(count, 1, off)
      return count
    }

    // ---- the sun's pass
    let sun_mat = new Float32Array(16)
    if (shadow) {
      sun_mat = shadow.matrix
      if (!g.smap || g.ssize !== size) {
        g.gfx.destroy(g.smap)
        g.smap = g.texture('depth32f', size, size, use_depth_target | use_sampled)
        g.ssize = size
      }
      gfx.begin_pass({ colours: [], depth: { texture: g.smap, clear: true, clear_depth: 1, store: true } })
      gfx.bind_pipeline(g.shadow_pipe)
      const S = g.sprog
      const shadow_pass = S.loc('uShadowPass'), shadow_mat = S.loc('uShadowMat'), model = S.loc('uModel'), posed_loc = S.loc('uPosed')
      S.i(shadow_pass, [1])
      S.mat4(shadow_mat, sun_mat)
      for (const c of shadow.casters) {
        const d = submitted[c]
        const m = mesh_of(d.mesh)
        if (!m || d.fade <= 0) continue
        S.mat4(model, d.matrix)
        let parts = g.dummy_float
        if (d.parts.length >= 16) (parts = pose_tex.get(d.parts)), S.i(posed_loc, [1])
        else S.i(posed_loc, [0])
        gfx.bind_texture('vertex', 0, parts, g.nearest)
        S.push(gfx)
        bind_mesh(m)
        stats_.shadow_triangles += draw_range(d, m) / 3
      }
      gfx.end_pass()
    }

    // ---- pass 1: the G-buffer
    {
      const pd = { colours: [M.ga, M.gb, M.gc, M.gd].map((t) => ({ texture: t, layer: 0, clear: true, clear_colour: [0, 0, 0, 0] })), depth: { texture: M.depth, clear: true, clear_depth: 1, store: false } }
      gfx.begin_pass(pd)
      if (style.before_meshes) style.before_meshes(gfx)
      gfx.bind_pipeline(g.gbuffer_pipe)
      const G = g.gprog
      const l = (n) => G.loc(n)
      G.f(l('uCenter'), [ctr[0], ctr[1], ctr[2]])
      G.f(l('uRight'), [right[0], right[1], right[2]])
      G.f(l('uUp'), [up[0], up[1], up[2]])
      G.f(l('uForward'), [forward[0], forward[1], forward[2]])
      G.f(l('uK'), [k])
      G.f(l('uDepthRange'), [range])
      G.f(l('uTie'), [style.tie ?? 0.005])
      G.f(l('uClipRange'), [persp ? range : or(proj.clip_far, range)])
      G.f(l('uSize'), [W, H])
      G.i(l('uGround'), [!persp && !style.depth_view ? 1 : 0])
      G.i(l('uPersp'), [persp ? 1 : 0])
      G.mat4(l('uProj'), proj.clip)
      G.f(l('uSun'), [s0[0] / sl, s0[1] / sl, s0[2] / sl])
      G.i(l('uShadowPass'), [0])
      G.f(l('uShadowK'), [shadow ? shadow_k : 0])
      if (shadow) G.mat4(l('uShadowMat'), sun_mat)
      gfx.bind_texture('fragment', 0, g.smap ? g.smap : g.dummy_r8, g.nearest)
      const lights = style.lights ?? []
      const nl = Math.min(kMeshLights, lights.length)
      const light_pos = new Float32Array(kMeshLights * 4), light_dir = new Float32Array(kMeshLights * 4)
      const light_i = new Float32Array(kMeshLights), light_tint = new Float32Array(kMeshLights), light_owner = new Float32Array(kMeshLights)
      for (let i = 0; i < nl; i++) {
        const L = lights[i]
        light_pos[i * 4] = L.pos[0], light_pos[i * 4 + 1] = L.pos[1], light_pos[i * 4 + 2] = L.pos[2]
        light_pos[i * 4 + 3] = L.radius ?? 1
        if (L.dir) {
          light_dir[i * 4] = L.dir[0], light_dir[i * 4 + 1] = L.dir[1], light_dir[i * 4 + 2] = L.dir[2]
          light_dir[i * 4 + 3] = or(L.cone, 0.8)
        }
        light_i[i] = L.intensity ?? 1
        light_tint[i] = L.tint ?? 0
        light_owner[i] = L.owner ?? 0
      }
      G.i(l('uLightCount'), [nl])
      if (nl) {
        G.fv(l('uLightPos'), 4, light_pos, kMeshLights)
        G.fv(l('uLightDir'), 4, light_dir, kMeshLights)
        G.fv(l('uLightI'), 1, light_i, kMeshLights)
        G.fv(l('uLightTint'), 1, light_tint, kMeshLights)
        G.fv(l('uLightOwner'), 1, light_owner, kMeshLights)
      }
      const u = {
        model: l('uModel'), snap: l('uSnap'), anchor: l('uAnchor'), look: l('uLook'), draw: l('uDraw'), owner: l('uOwner'), chunk: l('uChunk'),
        marked: l('uMarked'), snow_k: l('uSnowK'), wipe: l('uWipe'), fx: l('uFx'), slot_glow: l('uSlotGlow'), posed: l('uPosed'),
      }
      let triangles = 0
      // (Draws sharing a seam write the first one's id: one surface to the outline.)
      const seams = new Map()
      for (let i = 0; i < draws.length; i++) if (draws[i].seam && !seams.has(draws[i].seam)) seams.set(draws[i].seam, i)
      const glow = new Float32Array(kMeshSlots)
      for (let i = 0; i < draws.length; i++) {
        const d = draws[i]
        const m = mesh_of(d.mesh)
        if (!m || d.fade <= 0) continue
        const mm = d.matrix
        const at = d.anchor ? d.anchor : [mm[12], mm[13], mm[14]]
        // (Where the thing sits in the picture: its dither's anchor. An orthographic draw also snaps to that whole pixel.)
        const a = project(proj, at)
        const ax = a[0], ay = a[1], sx = Math.floor(ax + 0.5), sy = Math.floor(ay + 0.5)
        G.mat4(u.model, mm)
        G.f(u.snap, [persp ? 0 : sx - ax, persp ? 0 : -(sy - ay)])
        G.i(u.anchor, [sx, sy])
        G.i(u.look, [d.look])
        G.i(u.draw, [d.seam ? seams.get(d.seam) : i])
        G.f(u.owner, [d.owner])
        G.i(u.chunk, [Math.max(1, Math.min(31, js_round(d.chunk)))])
        G.i(u.marked, [d.marked ? 1 : 0])
        G.f(u.snow_k, [style.weather ? Math.max(0, Math.min(1, d.snow)) : 0])
        G.f(u.wipe, [d.wipe ? d.wipe[0] : -1, d.wipe ? d.wipe[1] : 0])
        G.f(u.fx, [d.light, d.flash, d.fade_invert ? -d.fade : d.fade, ambient])
        glow.fill(0)
        for (let j = 0; j < Math.min(kMeshSlots, d.glow.length); j++) glow[j] = d.glow[j]
        G.fv(u.slot_glow, 1, glow, kMeshSlots)
        let parts = g.dummy_float
        if (d.parts.length >= 16) (parts = pose_tex.get(d.parts)), G.i(u.posed, [1])
        else G.i(u.posed, [0])
        gfx.bind_texture('vertex', 0, parts, g.nearest)
        G.push(gfx)
        bind_mesh(m)
        triangles += draw_range(d, m) / 3
      }
      stats_.triangles = triangles
      gfx.end_pass()
    }

    // ---- pass 2: paint the G-buffer through the looks, into the target
    let depth = target.depth ?? null
    let clear_depth = clear !== null
    if (!depth) {
      if (!g.own_depth || g.own_w !== W || g.own_h !== H || g.own_format !== 'depth32f') {
        g.gfx.destroy(g.own_depth)
        g.own_depth = g.texture('depth32f', W, H, use_depth_target)
        g.own_w = W, (g.own_h = H), (g.own_format = 'depth32f')
        clear_depth = true
      }
      depth = g.own_depth
    }
    {
      const c0 = { texture: target.colour, layer: 0, clear: clear !== null, clear_colour: [0, 0, 0, 0] }
      if (clear) c0.clear_colour = [f32(clear[0]), f32(clear[1]), f32(clear[2]), f32(clear_alpha)]
      gfx.begin_pass({ colours: [c0], depth: { texture: depth, clear: clear_depth, clear_depth: 1, store: true } })
      gfx.bind_pipeline(tp.paint)
      const U = g.cprog
      const l = (n) => U.loc(n)
      U.f(l('uCenter'), [ctr[0], ctr[1], ctr[2]])
      U.f(l('uRight'), [right[0], right[1], right[2]])
      U.f(l('uUp'), [up[0], up[1], up[2]])
      U.f(l('uForward'), [forward[0], forward[1], forward[2]])
      U.f(l('uK'), [k])
      U.f(l('uSize'), [W, H])
      U.f(l('uDepthRange'), [range])
      U.i(l('uScreen'), [Math.trunc(screen)])
      U.f(l('uDither'), [dither])
      U.i(l('uOutline'), [Math.trunc(outline)])
      U.i(l('uDitherAnchor'), [style.dither_anchor_sprite ? 1 : 0])
      U.i(l('uIds'), [style.ids ? 1 : 0])
      U.i(l('uIdBase'), [Math.trunc(style.id_base ?? 0)])
      U.i(l('uHeightOn'), [0])
      U.f(l('uGap'), [gap])
      const fog = persp && style.fog ? style.fog : null
      U.f(l('uFog'), [fog ? fog.colour[0] : 0, fog ? fog.colour[1] : 0, fog ? fog.colour[2] : 0, fog ? Math.max(0, Math.min(1, or(fog.max, 1))) : 0])
      U.f(l('uFogRange'), [fog ? fog.near ?? 0 : 0, fog ? fog.far ?? 1 : 1, Math.max(1, js_round(fog && fog.steps != null ? fog.steps : 4))])
      U.f(l('uFogRay'), [proj.tan_half_fov * (W / H), proj.tan_half_fov])
      const fpic = filter_uniforms(style.filter ?? null), fmark = filter_uniforms(style.mark_filter ?? null)
      U.f(l('uTime'), [style.time ?? 0])
      U.i(l('uFKind'), [fpic.kind])
      U.f(l('uF0'), fpic.a)
      U.f(l('uF1'), fpic.b)
      U.f(l('uF2'), fpic.c)
      U.i(l('uGKind'), [fmark.kind])
      U.f(l('uG0'), fmark.a)
      U.f(l('uG1'), fmark.b)
      U.f(l('uG2'), fmark.c)
      U.i(l('uWxOn'), [wx ? 1 : 0])
      if (wx) {
        U.i(l('uWxPersp'), [persp ? 1 : 0])
        U.f(l('uWxAmt'), [Math.max(0, or(wx.snow, 0)), Math.max(0, Math.min(1, or(wx.wet, 0))), Math.max(0, Math.min(1, or(wx.rain, 0))), or(wx.time, 0)])
        U.i(l('uWxRamp'), [wx.snow_ramp ? wx.snow_ramp[0] : 0, wx.snow_ramp ? wx.snow_ramp[1] : 0])
        U.i(l('uWxMapOn'), [wx.map ? 1 : 0])
        if (wx.map) {
          const mp = wx.map
          U.f(l('uWxBox'), mp.box)
          U.f(l('uWxAlt'), [mp.altitudes[0], Math.max(mp.altitudes[0] + 1, mp.altitudes[1]), Math.max(mp.altitudes[1] + 2, mp.altitudes[2])])
        }
      }
      const tint_ramps = new Int32Array(48)
      const tints = style.tints ?? []
      for (let i = 0; i < Math.min(24, tints.length); i++) tint_ramps[i * 2] = tints[i][0], (tint_ramps[i * 2 + 1] = tints[i][1])
      U.iv(l('uTints'), 2, tint_ramps, 24)
      let chunk_max = 1
      for (const d of draws) chunk_max = Math.max(chunk_max, Math.trunc(Math.min(31, js_round(d.chunk))))
      U.i(l('uChunkMax'), [chunk_max])
      const axes = Float32Array.of(right[0], right[1], right[2], up[0], up[1], up[2], forward[0], forward[1], forward[2])
      U.fv(l('uMirrorAxes'), 3, axes, 3)
      U.f(l('uMirrorK'), [k, style.mirror ?? 260])
      U.f(l('kFlip'), [bottom_up ? 0 : 1, H])
      const sb = new Array(U.fs.samplers.length).fill(null).map(() => [g.dummy_r8, g.nearest])
      const put = (name, t, lin = false) => {
        const at = U.sampler(name, false)
        if (at >= 0) sb[at] = [t, lin ? g.linear : g.nearest]
      }
      put('uPages', g.dummy_array)
      put('uWallArt', g.dummy_array)
      put('uHeights', g.dummy_array)
      put('uPalette', g.palette)
      put('uLooks', g.looks)
      put('uPaints', g.paints)
      put('uPlaces', g.places)
      put('uDecals', g.decals)
      put('uGA', M.ga)
      put('uGB', M.gb)
      put('uGC', M.gc)
      put('uGD', M.gd)
      put('uWxMap', wx && wx.map && g.wx_map ? g.wx_map : g.dummy_r8, true)
      for (let i = 0; i < sb.length; i++) gfx.bind_texture('fragment', i, sb[i][0], sb[i][1])
      U.push(gfx)
      gfx.draw(3)
      gfx.end_pass()
    }

    // ---- pass 3: bloom (bloom.ts), bounded to the emitting meshes plus the kernel's reach
    let rect = null
    if (reach > 0 && (style.bloom_scissor ?? true)) {
      let left = W, bottom = H, rgt = 0, top = 0
      for (const d of draws) {
        if (!has_bloom(d.bloom) || !mesh_of(d.mesh)) continue
        if (d.seam) {
          left = bottom = 0, (rgt = W), (top = H)
          break
        }
        const b = bounds_for(d)
        const r = screen_bounds(proj, b.lo, b.hi, d.matrix, Math.min(kBloomReach, js_round(reach)) + 1)
        if (!r[2] || !r[3]) continue
        left = Math.min(left, r[0]), (bottom = Math.min(bottom, r[1])), (rgt = Math.max(rgt, r[0] + r[2])), (top = Math.max(top, r[1] + r[3]))
      }
      rect = [left, bottom, Math.max(0, rgt - left), Math.max(0, top - bottom)]
    }
    stats_.bloom_pixels = reach > 0 && blooming ? (rect ? rect[2] * rect[3] : W * H) : 0
    if (!(reach > 0) || !blooming || (rect && (!rect[2] || !rect[3]))) return true
    const r = rect ? rect : [0, 0, W, H]
    const x = Math.max(r[0], 0), y = Math.max(r[1], 0)
    const w = Math.max(0, Math.min(r[0] + r[2], W) - x), h = Math.max(0, Math.min(r[1] + r[3], H) - y)
    if (!w || !h) return true
    const radius = Math.trunc(Math.max(0, Math.min(kBloomReach, js_round(reach))))
    const bloom_cache = style.bloom_cache ?? true
    const separable = !!style.bloom_separable && bloom_cache && radius > 1 && w * h >= 4096
    const cache = bloom_cache && radius > 1 && w * h >= 4096
    const fullscreen = (into, also, pipe, P, textures, scissor) => {
      const colours = [{ texture: into }]
      if (also) colours.push({ texture: also })
      gfx.begin_pass({ colours })
      gfx.bind_pipeline(pipe)
      gfx.set_scissor(scissor[0], scissor[1], scissor[2], scissor[3])
      const sb = new Array(P.fs.samplers.length).fill(g.dummy_r8)
      for (const [name, t] of textures) {
        const at = P.sampler(name, false)
        if (at >= 0) sb[at] = t
      }
      for (let i = 0; i < sb.length; i++) gfx.bind_texture('fragment', i, sb[i], g.nearest)
      P.push(gfx)
      gfx.draw(3)
      gfx.end_pass()
    }
    const rows = (P) => {
      P.i(P.loc('uRows'), [nrows])
      P.i(P.loc('uReach'), [radius])
    }
    let emission = null, mask = null, best = null, energy = null
    if (cache) {
      const T = g.bloom_targets_for(W, H)
      emission = T.emission, (mask = T.mask), (best = T.best), (energy = T.energy)
      const tx = Math.trunc(x / kBloomTile), ty = Math.trunc(y / kBloomTile), tr = Math.trunc((x + w + kBloomTile - 1) / kBloomTile), tt = Math.trunc((y + h + kBloomTile - 1) / kBloomTile)
      const step = separable ? 1 : kBloomReduce
      const sx = Math.max(0, Math.floor((tx * kBloomTile - radius) / step) * step), sy = Math.max(0, Math.floor((ty * kBloomTile - radius) / step) * step)
      const ex = Math.min(W, Math.ceil((tr * kBloomTile + radius) / step) * step), ey = Math.min(H, Math.ceil((tt * kBloomTile + radius) / step) * step)
      rows(g.bloom_emission)
      fullscreen(T.emission, null, g.emission_pipe, g.bloom_emission, [['uGA', M.ga], ['uGB', M.gb], ['uBloom', g.bloom_table]], [sx, sy, ex - sx, ey - sy])
      if (separable) {
        rows(g.bloom_horizontal)
        fullscreen(T.best, T.energy, g.horizontal_pipe, g.bloom_horizontal, [['uEmission', T.emission]], [x, sy, w, Math.min(H, y + h + radius) - sy])
      } else {
        const rx = Math.trunc(sx / kBloomReduce), ry = Math.trunc(sy / kBloomReduce)
        fullscreen(T.reduced, null, g.reduce_pipe, g.bloom_reduce, [['uEmission', T.emission]], [rx, ry, Math.ceil(ex / kBloomReduce) - rx, Math.ceil(ey / kBloomReduce) - ry])
        rows(g.bloom_mask)
        fullscreen(T.mask, null, g.mask_pipe, g.bloom_mask, [['uEmission', T.reduced]], [tx, ty, tr - tx, tt - ty])
      }
    }
    const P = separable ? g.bloom_vertical : cache ? g.bloom_cached : g.bloom_direct
    rows(P)
    P.f(P.loc('kFlip'), [bottom_up ? 0 : 1, H])
    const final_scissor = rect ? [x, bottom_up ? y : H - (y + h), w, h] : [0, 0, W, H]
    const textures = [['uGA', M.ga], ['uGB', M.gb], ['uBloom', g.bloom_table], ['uEmission', emission], ['uMask', mask], ['uHorizontal', best], ['uEnergy', energy]].filter((e) => e[1])
    fullscreen(target.colour, null, separable ? tp.vertical : cache ? tp.cached : tp.bloom, P, textures, final_scissor)
    return true
  }

  /** Pixel sprites after draw(): SpriteDraw { texture, x, y, w, h, depth }. */
  draw_sprites(target, sprites, range = 1000) {
    const g = this.g_
    if (sprites.length === 0) return true
    const W = target.width, H = target.height
    if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false
    const gfx = g.gfx
    const tp = g.target_pipelines(target.format ?? 'rgba8', target.depth ? (target.depth_format ?? 'depth32f') : 'depth32f')
    const depth = target.depth ? target.depth : g.own_depth
    if (!tp || !tp.sprite || !depth) return false
    const v = new Float32Array(sprites.length * 30)
    let o = 0
    for (const s of sprites) {
      const x0 = f32(Math.floor(s.x)), y0 = f32(Math.floor(s.y)), x1 = f32(x0 + f32(s.w)), y1 = f32(y0 + f32(s.h))
      const z = f32(Math.min(1, Math.max(0, 0.5 + (s.depth ?? 0) / range)))
      const nx = (x) => f32(f32(f32(x / f32(W)) * 2) - 1)
      const ny = (y) => (target.bottom_up && !gfx.bottom_up() ? f32(f32(f32(y / f32(H)) * 2) - 1) : f32(1 - f32(f32(y / f32(H)) * 2)))
      for (const c of [[x0, y0, 0, 0], [x1, y0, 1, 0], [x1, y1, 1, 1], [x0, y0, 0, 0], [x1, y1, 1, 1], [x0, y1, 0, 1]]) {
        v[o++] = nx(c[0]), (v[o++] = ny(c[1])), (v[o++] = z), (v[o++] = c[2]), (v[o++] = c[3])
      }
    }
    if (g.sprite_capacity < v.byteLength) {
      gfx.destroy(g.sprite_buffer)
      g.sprite_capacity = Math.max(v.byteLength, 64 * 30 * 4)
      g.sprite_buffer = g.vertex_buffer(g.sprite_capacity)
    }
    gfx.update_buffer(g.sprite_buffer, v, v.byteLength)
    gfx.begin_pass({ colours: [{ texture: target.colour }], depth: { texture: depth, clear: false, clear_depth: 1, store: true } })
    gfx.bind_pipeline(tp.sprite)
    gfx.bind_vertex_buffer(0, g.sprite_buffer)
    for (let i = 0; i < sprites.length; i++) {
      if (!sprites[i].texture) continue
      gfx.bind_texture('fragment', 0, sprites[i].texture, g.nearest)
      gfx.draw(6, 1, i * 6)
    }
    gfx.end_pass()
    return true
  }

  /** drawVolumes: kVolumeFloats a volume. */
  draw_volumes(target, view, volumes, style = {}) {
    const g = this.g_
    const count = Math.floor(volumes.length / kVolumeFloats)
    if (count <= 0) return true
    const W = target.width, H = target.height
    if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false
    const gfx = g.gfx
    const bottom_up = !!target.bottom_up || gfx.bottom_up()
    const tp = g.target_pipelines(target.format ?? 'rgba8', target.depth ? (target.depth_format ?? 'depth32f') : 'depth32f')
    if (!tp) return false
    if (!g.palette) {
      console.error('keel mesh pass: set_looks first.')
      return false
    }
    const depth = target.depth ? target.depth : g.own_depth
    if (!depth) {
      console.error("keel mesh pass: draw_volumes needs the target's depth (or a draw() first)")
      return false
    }
    let view_yaw = 0
    const proj = projection_for(view, W, H, (y) => (view_yaw = y))
    const persp = proj.persp
    const s0 = style.sun ?? default_mesh_sun(proj, view_yaw)
    let sl = Math.hypot(s0[0], s0[1], s0[2])
    if (!(sl !== 0)) sl = 1
    const data = volumes instanceof Float32Array ? volumes.subarray(0, count * kVolumeFloats) : Float32Array.from(volumes.slice(0, count * kVolumeFloats))
    if (g.volume_capacity < data.byteLength) {
      gfx.destroy(g.volume_buffer)
      g.volume_capacity = Math.max(data.byteLength, 512 * kVolumeFloats * 4)
      g.volume_buffer = g.vertex_buffer(g.volume_capacity)
    }
    gfx.update_buffer(g.volume_buffer, data, data.byteLength)
    gfx.begin_pass({ colours: [{ texture: target.colour }], depth: { texture: depth, clear: false, clear_depth: 1, store: true } })
    gfx.bind_pipeline(bottom_up ? tp.volume_gl : tp.volume)
    const V = g.vprog
    const l = (n) => V.loc(n)
    V.f(l('uCenter'), proj.origin)
    V.f(l('uRight'), proj.right)
    V.f(l('uUp'), proj.up)
    V.f(l('uForward'), proj.forward)
    V.f(l('uSun'), [s0[0] / sl, s0[1] / sl, s0[2] / sl])
    V.f(l('uK'), [proj.k])
    V.f(l('uDepthRange'), [proj.depth_range])
    V.f(l('uTie'), [style.tie ?? 0.005])
    V.f(l('uSize'), [W, H])
    V.i(l('uGround'), [!persp && !style.depth_view ? 1 : 0])
    V.i(l('uPersp'), [persp ? 1 : 0])
    V.mat4(l('uProj'), proj.clip)
    V.f(l('uTanH'), [proj.tan_half_fov])
    V.f(l('uTime'), [style.time ?? 0])
    V.f(l('uDensity'), [style.density ?? 0.5])
    V.i(l('uScreen'), [Math.trunc(style.screen ?? 4)])
    V.i(l('uSteps'), [Math.trunc(Math.max(2, Math.min(16, style.steps ?? 8)))])
    V.i(l('uPaletteRow'), [detail.kPaletteRow])
    V.f(l('kFlip'), [bottom_up ? 0 : 1, H])
    gfx.bind_texture('fragment', 0, g.palette, g.nearest)
    V.push(gfx)
    gfx.bind_vertex_buffer(0, g.corners)
    gfx.bind_vertex_buffer(1, g.volume_buffer)
    gfx.draw(4, count)
    gfx.end_pass()
    return true
  }

  /** setPalette: colours ([r, g, b] bytes) and ramps ([name, [base, length]]). */
  set_particle_palette(colours, ramps) {
    const g = this.g_
    const rows = Math.max(1, Math.floor((colours.length + 255) / 256))
    g.particle_palette_bytes = new Uint8Array(256 * rows * 4)
    for (let i = 0; i < colours.length; i++) {
      for (let c = 0; c < 3; c++) g.particle_palette_bytes[i * 4 + c] = colours[i][c]
      g.particle_palette_bytes[i * 4 + 3] = 255
    }
    g.particle_ramps = new Map()
    for (const [name, r] of ramps) g.particle_ramps.set(name, r)
    g.particle_palette_dirty = true
  }

  /** createParticleRenderer's draw. ParticleFrame { styles, ramps, slots, count, now, flow }. */
  draw_particles(target, cam, frame) {
    const g = this.g_
    if (!(frame.count > 0)) return true
    const W = target.width, H = target.height
    if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false
    const gfx = g.gfx
    const bottom_up = !!target.bottom_up || gfx.bottom_up()
    const tp = g.target_pipelines(target.format ?? 'rgba8', target.depth ? (target.depth_format ?? 'depth32f') : 'depth32f')
    if (!tp) return false
    const depth = target.depth ? target.depth : g.own_depth
    if (!depth || !g.particle_palette_bytes || g.particle_palette_bytes.length === 0) {
      console.error("keel mesh pass: draw_particles needs the target's depth (or a draw() first) and set_particle_palette")
      return false
    }
    const { kMaxStyles, kStyleWidth, kCurveSamples, kStateWidth } = detail
    const styles = new Float32Array(kMaxStyles * kStyleWidth * 4)
    const fs_ = frame.styles ?? EMPTY
    styles.set(fs_.length > styles.length ? fs_.slice(0, styles.length) : fs_)
    const ramps = frame.ramps ?? EMPTY
    for (let s = 0; s < ramps.length && s < kMaxStyles; s++) {
      const r = g.particle_ramps.get(ramps[s])
      const o = (s * kStyleWidth + kCurveSamples + 1) * 4
      styles[o] = r ? r[0] : 0
      styles[o + 1] = Math.max(1, r ? r[1] : 1)
    }
    const rows = Math.max(1, Math.floor((frame.count + kStateWidth - 1) / kStateWidth))
    if (g.state_rows < rows) {
      for (let k = 0; k < 4; k++) {
        gfx.destroy(g.particle_state[k])
        g.particle_state[k] = g.texture('rgba32f', kStateWidth, rows, use_sampled)
      }
      g.state_rows = rows
    }
    const slots = frame.slots ?? EMPTY
    const uploads = []
    for (let k = 0; k < 4; k++) {
      const state = new Float32Array(kStateWidth * rows * 4)
      for (let i = 0; i < frame.count && i * 16 + 16 <= slots.length; i++) for (let c = 0; c < 4; c++) state[i * 4 + c] = slots[i * 16 + k * 4 + c]
      uploads.push({ texture: g.particle_state[k], data: state, w: kStateWidth, h: rows })
    }
    if (!g.particle_styles) g.particle_styles = g.texture('rgba32f', kStyleWidth, kMaxStyles, use_sampled)
    uploads.push({ texture: g.particle_styles, data: styles, w: kStyleWidth, h: kMaxStyles })
    const prows = g.particle_palette_bytes.length / (256 * 4)
    if (g.particle_palette_dirty) {
      gfx.destroy(g.particle_palette)
      g.particle_palette = g.texture('rgba8', 256, prows, use_sampled)
      uploads.push({ texture: g.particle_palette, data: g.particle_palette_bytes, w: 256, h: prows })
      g.particle_palette_dirty = false
    }
    g.upload(uploads)
    gfx.begin_pass({ colours: [{ texture: target.colour }], depth: { texture: depth, clear: false, clear_depth: 1, store: true } })
    gfx.bind_pipeline(bottom_up ? tp.particle_gl : tp.particle)
    const P = g.pprog
    const l = (n) => P.loc(n)
    const center = cam.center ?? [0, 0, 0]
    const eye = cam.eye ? cam.eye : center
    const ppm = cam.pixels_per_metre ?? 1
    P.f(l('uCenter'), center)
    P.f(l('uRight'), cam.right ?? [1, 0, 0])
    P.f(l('uUp'), cam.up ?? [0, 1, 0])
    P.f(l('uForward'), cam.forward ?? [0, 0, 1])
    P.f(l('uK'), [ppm])
    P.f(l('uPersp'), [cam.eye ? 1 : 0])
    P.f(l('uEye'), eye)
    P.f(l('uTan'), [Math.tan(or(cam.fov, 1) / 2)])
    P.f(l('uClip'), [or(cam.near, 0.3), or(cam.far, 90)])
    P.f(l('uContract'), [cam.contract ? 1 : 0])
    P.f(l('uSize'), [W, H])
    P.f(l('uDepthRange'), [(Math.max(W, H) / ppm) * 4])
    P.f(l('uNow'), [frame.now ?? 0])
    P.f(l('uFlow'), [frame.flow ?? 0])
    P.f(l('kFlip'), [bottom_up ? 0 : 1, H])
    const vs = new Array(P.vs.samplers.length).fill(g.dummy_float)
    const state_names = ['uT0', 'uT1', 'uT2', 'uT3']
    for (let k = 0; k < 4; k++) {
      const at = P.sampler(state_names[k], true)
      if (at >= 0) vs[at] = g.particle_state[k]
    }
    let at = P.sampler('uStyles', true)
    if (at >= 0) vs[at] = g.particle_styles
    for (let i = 0; i < vs.length; i++) gfx.bind_texture('vertex', i, vs[i], g.nearest)
    const fs = new Array(P.fs.samplers.length).fill(g.dummy_r8)
    if ((at = P.sampler('uPalette', false)) >= 0) fs[at] = g.particle_palette
    if ((at = P.sampler('uSprites', false)) >= 0) fs[at] = g.sprites
    for (let i = 0; i < fs.length; i++) gfx.bind_texture('fragment', i, fs[i], g.nearest)
    P.push(gfx)
    gfx.bind_vertex_buffer(0, g.corners)
    gfx.draw(4, frame.count)
    gfx.end_pass()
    return true
  }

  /** A picture owned by the pass, laid out as WebGL's (bottom_up). */
  picture(width, height) {
    const g = this.g_
    if (!g.pic_colour || g.pic_w !== width || g.pic_h !== height) {
      g.gfx.destroy(g.pic_colour)
      g.gfx.destroy(g.pic_depth)
      g.pic_colour = g.texture('rgba8', width, height, use_colour_target | use_sampled)
      g.pic_depth = g.texture('depth32f', width, height, use_depth_target | use_sampled)
      g.pic_w = width, (g.pic_h = height)
    }
    return { colour: g.pic_colour, format: 'rgba8', depth: g.pic_depth, depth_format: 'depth32f', width, height, bottom_up: true }
  }
  /** Shows a bottom-up picture in a target of the same size. */
  present(picture, into) { this.g_.gfx.blit(picture.colour, into, !this.g_.gfx.bottom_up()) }
  /** A Promise of a target's colour: R, G, B, A bytes, the picture's top row first. */
  read(target) { return this.g_.gfx.read_rgba8(target.colour, !!target.bottom_up || this.g_.gfx.bottom_up()) }

  stats() { return this.stats_ }
}

/** A pixel view as the orthographic shot with its own range, or the projection; `yaw_out` gets the view's yaw. */
function projection_for(view, W, H, yaw_out) {
  const pv = view.clip === undefined ? view : null
  const proj = pv ? projection_of(shot_of_view(pv), W, H, (Math.max(W, H) / (pv.pixels_per_metre ?? 24)) * 4) : view
  yaw_out(pv ? pv.yaw ?? 0 : Math.atan2(proj.forward[0], proj.forward[2]))
  return proj
}

function empty_mesh() {
  return { vertices: null, indices: null, count: 0, lo: [0, 0, 0], hi: [0, 0, 0], bounds: [0, 0, 0, 0, 0, 0], parts: new Map(), live: false }
}

// ---------------------------------------------------------------- GPU state

class Gpu {
  constructor(gfx) {
    this.gfx = gfx
    const U = (v, f) => new Uniforms(v, f)
    this.gprog = U('keelmesh_mesh_vert', 'keelmesh_gbuffer_frag')
    this.sprog = U('keelmesh_mesh_vert', 'keelmesh_shadow_frag')
    this.cprog = U('keelmesh_fullscreen_vert', 'keelmesh_paint_frag')
    this.bloom_direct = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_frag')
    this.bloom_cached = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_cached_frag')
    this.bloom_vertical = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_vertical_frag')
    this.bloom_emission = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_emission_frag')
    this.bloom_reduce = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_reduce_frag')
    this.bloom_mask = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_mask_frag')
    this.bloom_horizontal = U('keelmesh_fullscreen_vert', 'keelmesh_bloom_horizontal_frag')
    this.vprog = U('keelmesh_volume_vert', 'keelmesh_volume_frag')
    this.pprog = U('keelmesh_particle_vert', 'keelmesh_particle_frag')
    this.meshes = []
    this.keys = new Map()
    this.free_ids = []
    this.palette = this.looks = this.paints = this.places = this.decals = null
    this.dummy_float = this.dummy_array = this.dummy_r8 = null
    this.nearest = this.linear = null
    this.gbuffers = []
    this.smap = null
    this.ssize = 0
    this.poses = []
    this.wx_map = null
    this.wx_key = null
    this.wx_version = -1
    this.wx_w = this.wx_h = 0
    this.own_depth = null
    this.own_w = this.own_h = 0
    this.own_format = 'none'
    this.bloom_table = null
    this.bloom_rows = 0
    this.bloom_targets = []
    this.corners = null
    this.volume_buffer = null
    this.volume_capacity = 0
    this.particle_state = [null, null, null, null]
    this.state_rows = 0
    this.particle_styles = this.particle_palette = this.sprites = null
    this.particle_palette_bytes = null
    this.particle_ramps = new Map()
    this.particle_palette_dirty = true
    this.shadow_pipe = this.gbuffer_pipe = this.emission_pipe = this.reduce_pipe = this.mask_pipe = this.horizontal_pipe = null
    this.sprite_buffer = null
    this.sprite_capacity = 0
    this.pic_colour = this.pic_depth = null
    this.pic_w = this.pic_h = 0
    this.target_pipes = []
    this.broken = false
    this.programs = new Map()
  }

  program(vsn, fsn) {
    const key = vsn + '+' + fsn
    if (this.programs.has(key)) return this.programs.get(key)
    const error = { message: '' }
    const p = this.gfx.embedded_program(vsn, fsn, error)
    if (!p) console.error(`keel mesh pass: ${vsn} + ${fsn}: ${error.message}`)
    this.programs.set(key, p)
    return p
  }

  texture(format, w, h, use, layers = 1, array = false) {
    const error = { message: '' }
    const t = this.gfx.create_texture({ format, width: Math.max(1, w), height: Math.max(1, h), layers, array, use }, error)
    if (!t) console.error(`keel mesh pass: texture: ${error.message}`)
    return t
  }
  vertex_buffer(bytes, use = 'vertex') { return this.gfx.create_buffer(use, bytes) }

  /** { texture, data, w, h } or { buffer, data }, before any render pass. */
  upload(items) {
    for (const u of items) {
      if (u.texture) this.gfx.update_texture(u.texture, { x: 0, y: 0, layer: 0, width: u.w, height: u.h }, u.data)
      else if (u.buffer) this.gfx.update_buffer(u.buffer, u.data, u.data.byteLength)
    }
  }

  pipeline(vsn, fsn, colours, depth, blend, mesh_input, instanced = 0) {
    const program = this.program(vsn, fsn)
    if (!program) return null
    const pi = { program, layouts: [], attributes: [] }
    if (mesh_input) {
      pi.layouts = [{ stride: kVertexFloats * 4, instanced: false }]
      pi.attributes = [
        { location: 0, slot: 0, format: 'float3', offset: 0 }, { location: 1, slot: 0, format: 'float3', offset: 12 }, { location: 2, slot: 0, format: 'float4', offset: 24 },
        { location: 3, slot: 0, format: 'float3', offset: 40 }, { location: 4, slot: 0, format: 'float1', offset: 52 },
      ]
    }
    if (instanced) {
      pi.layouts = [{ stride: 8, instanced: false }]
      pi.attributes = [{ location: 0, slot: 0, format: 'float2', offset: 0 }]
      if (instanced === 2) {
        pi.layouts.push({ stride: kVolumeFloats * 4, instanced: true })
        pi.attributes.push({ location: 1, slot: 1, format: 'float4', offset: 0 }, { location: 2, slot: 1, format: 'float4', offset: 16 }, { location: 3, slot: 1, format: 'float2', offset: 32 })
      }
    }
    pi.topology = instanced ? 'triangle_strip' : 'triangles'
    pi.cull = 'none'
    pi.depth_test = pi.depth_write = depth !== null
    pi.depth_compare = 'less_equal'
    pi.blend = blend ? 'premultiplied' : 'none'
    pi.colours = colours
    pi.depth = depth ?? 'none'
    const error = { message: '' }
    const p = this.gfx.create_pipeline(pi, error)
    if (!p) console.error(`keel mesh pass: pipeline ${fsn}: ${error.message}`)
    return p
  }

  fixed_pipelines() {
    if (this.shadow_pipe) return true
    if (this.broken) return false
    const D32 = 'depth32f'
    this.shadow_pipe = this.pipeline('keelmesh_mesh_vert', 'keelmesh_shadow_frag', [], D32, false, true)
    this.gbuffer_pipe = this.pipeline('keelmesh_mesh_vert', 'keelmesh_gbuffer_frag', ['rgba8', 'rgba32ui', 'rgba16i', 'rgba8'], D32, false, true)
    this.emission_pipe = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_emission_frag', ['rgba8'], null, false, false)
    this.reduce_pipe = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_reduce_frag', ['r8'], null, false, false)
    this.mask_pipe = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_mask_frag', ['r8'], null, false, false)
    this.horizontal_pipe = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_horizontal_frag', ['rgba8', 'r8'], null, false, false)
    this.broken = !this.shadow_pipe || !this.gbuffer_pipe || !this.emission_pipe || !this.reduce_pipe || !this.mask_pipe || !this.horizontal_pipe
    return !this.broken
  }

  sprite_pipeline(colour, depth) {
    const program = this.program('keelmesh_sprite_vert', 'keelmesh_sprite_frag')
    if (!program) return null
    const error = { message: '' }
    const p = this.gfx.create_pipeline({
      program, layouts: [{ stride: 20, instanced: false }], attributes: [{ location: 0, slot: 0, format: 'float3', offset: 0 }, { location: 1, slot: 0, format: 'float2', offset: 12 }],
      depth_test: true, depth_write: true, depth_compare: 'less_equal', colours: [colour], depth,
    }, error)
    if (!p) console.error(`keel mesh pass: sprite pipeline: ${error.message}`)
    return p
  }

  target_pipelines(colour, depth) {
    for (const t of this.target_pipes) if (t.colour === colour && t.depth === depth) return t.paint ? t : null
    const t = { colour, depth }
    t.paint = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_paint_frag', [colour], depth, false, false)
    t.bloom = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_frag', [colour], null, true, false)
    t.cached = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_cached_frag', [colour], null, true, false)
    t.vertical = this.pipeline('keelmesh_fullscreen_vert', 'keelmesh_bloom_vertical_frag', [colour], null, true, false)
    t.volume = this.pipeline('keelmesh_volume_vert', 'keelmesh_volume_frag', [colour], depth, false, false, 2)
    t.particle = this.pipeline('keelmesh_particle_vert', 'keelmesh_particle_frag', [colour], depth, false, false, 1)
    // (The "_gl" variants exist for SDL's clip flip alone: the live shaders are already WebGL's, on both browser backends.)
    t.volume_gl = t.volume
    t.particle_gl = t.particle
    t.sprite = this.sprite_pipeline(colour, depth)
    if (!t.volume || !t.particle || !t.sprite) t.paint = null
    if (!t.bloom || !t.cached || !t.vertical) t.paint = null
    this.target_pipes.push(t)
    return t.paint ? t : null
  }

  gbuffer(w, h) {
    const i = this.gbuffers.findIndex((b) => b.w === w && b.h === h)
    if (i >= 0) {
      const b = this.gbuffers.splice(i, 1)[0]
      this.gbuffers.push(b)
      return b
    }
    if (this.gbuffers.length >= 2) {
      const old = this.gbuffers.shift()
      for (const t of [old.ga, old.gb, old.gc, old.gd, old.depth]) this.gfx.destroy(t)
    }
    const target = use_colour_target | use_sampled
    const b = { w, h, ga: this.texture('rgba8', w, h, target), gb: this.texture('rgba32ui', w, h, target), gc: this.texture('rgba16i', w, h, target), gd: this.texture('rgba8', w, h, target), depth: this.texture('depth32f', w, h, use_depth_target) }
    this.gbuffers.push(b)
    return b
  }

  bloom_targets_for(w, h) {
    const i = this.bloom_targets.findIndex((b) => b.w === w && b.h === h)
    if (i >= 0) {
      const b = this.bloom_targets.splice(i, 1)[0]
      this.bloom_targets.push(b)
      return b
    }
    if (this.bloom_targets.length >= 2) {
      const old = this.bloom_targets.shift()
      for (const t of [old.emission, old.mask, old.reduced, old.best, old.energy]) this.gfx.destroy(t)
    }
    const target = use_colour_target | use_sampled
    const b = { w, h }
    b.mw = Math.trunc((w + kBloomTile - 1) / kBloomTile), b.mh = Math.trunc((h + kBloomTile - 1) / kBloomTile)
    b.rw = Math.trunc((w + kBloomReduce - 1) / kBloomReduce), b.rh = Math.trunc((h + kBloomReduce - 1) / kBloomReduce)
    b.emission = this.texture('rgba8', w, h, target)
    b.mask = this.texture('r8', b.mw, b.mh, target)
    b.reduced = this.texture('r8', b.rw, b.rh, target)
    b.best = this.texture('rgba8', w, h, target)
    b.energy = this.texture('r8', w, h, target)
    this.bloom_targets.push(b)
    return b
  }
}
