// native/gpu/src/mesh_pass_project.cpp's projection contract (@keel-engine/bake project.ts): Projection, projection_of and
// Projection.project, the piece of keel_gpu the space game's mesh_view builds on. Trig is the platform's here as there (Math vs the
// C library), so tan_half_fov and k can differ in the last bit; clip is float32, as WebGL rounds it.
export const kDepthRange = 140
export const kNear = 0.05

const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
function norm(v) {
  let l = Math.hypot(v[0], v[1], v[2])
  if (!(l !== 0)) l = 1
  return [v[0] / l, v[1] / l, v[2] / l]
}

function axes_of(shot) {
  if (shot.kind === 'ortho') {
    const cy = Math.cos(shot.yaw), sy = Math.sin(shot.yaw), cp = Math.cos(shot.pitch), sp = Math.sin(shot.pitch)
    const forward = [sy * cp, -sp, cy * cp]
    const right = [cy, 0, -sy]
    return { right, up: cross(forward, right), forward }
  }
  const delta = [shot.target[0] - shot.eye[0], shot.target[1] - shot.eye[1], shot.target[2] - shot.eye[2]]
  const forward = Math.hypot(delta[0], delta[1], delta[2]) > 1e-12 ? norm(delta) : [0, 0, 1]
  const reference_up = Math.hypot(forward[0], forward[2]) < 1e-8 ? [0, 0, 1] : [0, 1, 0]
  const right = norm(cross(reference_up, forward))
  return { right, up: cross(forward, right), forward }
}

/** Picture pixels (x right, y down) and the contract depth 0..1, as Projection::project. */
export function project(P, p) {
  const d = [p[0] - P.origin[0], p[1] - P.origin[1], p[2] - P.origin[2]]
  const fd = dot(d, P.forward)
  const depth = Math.max(0.0, Math.min(1.0, 0.5 + fd / P.depth_range))
  const w = P.width, h = P.height
  if (!P.persp) return [w / 2 + dot(d, P.right) * P.k, h / 2 - dot(d, P.up) * P.k, depth]
  const z = Math.max(1e-4, fd)
  return [w / 2 + (dot(d, P.right) / (z * P.tan_half_fov * (w / h))) * (w / 2), h / 2 - (dot(d, P.up) / (z * P.tan_half_fov)) * (h / 2), depth]
}

/** shot: { kind: 'persp', eye, target, fov } or { kind: 'ortho', center, yaw, pitch, k }. clip: { near, far } (either null). */
export function projection_of(shot, width, height, far = kDepthRange, focal = null, clip = {}) {
  const a = axes_of(shot)
  const persp = shot.kind !== 'ortho'
  const cnear = clip.near ?? null, cfar = clip.far ?? null
  const origin = persp ? shot.eye : shot.center
  const dist = persp ? (focal !== null ? focal : Math.max(1.0, Math.hypot(shot.target[0] - shot.eye[0], shot.target[1] - shot.eye[1], shot.target[2] - shot.eye[2]))) : 0
  const tan = persp ? Math.tan(shot.fov / 2) : 0
  const k = persp ? height / 2.0 / (tan * dist) : shot.k
  const m = new Float32Array(16)
  if (!persp) {
    const sx = (2 * k) / width, sy = (2 * k) / height, sz = 2 / (cfar !== null ? cfar : far)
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
    const near = cnear !== null ? cnear : kNear, hw = cfar !== null ? cfar : far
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
    persp, origin: [...origin], right: a.right, up: a.up, forward: a.forward, clip: m,
    depth_range: far, clip_near: cnear !== null && persp ? cnear : null, clip_far: cfar,
    k, tan_half_fov: tan, width, height,
  }
}
