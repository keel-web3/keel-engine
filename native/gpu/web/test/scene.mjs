// The MeshPass test scene (gfx_smoke.cpp's frame: look meshes with a look, sun, a lamp's light, shadows, bloom, smoke, sparks, a
// sprite) drawn at 1280x720 on WebGL2 and on WebGPU in one page, each read back. With ?report=1 it posts each picture's bytes and
// what it saw to the runner (run.mjs): /raw/NAME, then /done with JSON.
import { MeshPass, projection_of, kVolumeFloats, VolumeKind } from '../mesh_pass.js'
import { make_webgl2_gfx } from '../gfx_webgl2.js'
import { make_webgpu_gfx } from '../gfx_webgpu.js'
import { ahead } from '../ahead_wgsl.js'
import { text_key } from '../gfx.js'

const W = 1280, H = 720
const query = new URLSearchParams(location.search)
const report = query.has('report')
const log = (t) => { document.getElementById('log').textContent += t + '\n' }
const post = (path, body) => (report ? fetch(path, { method: 'POST', body }) : Promise.resolve())

const bytes = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0))
const floats = (s) => new Float32Array(bytes(s).buffer)
const words = (s) => new Uint32Array(bytes(s).buffer)

async function draw_frame(gfx, data, canvas) {
  const pass = new MeshPass(gfx)
  const L = data.looks
  pass.set_looks({
    palette: { width: L.palette.width, height: L.palette.height, rgba: bytes(L.palette.rgba) },
    paints: { width: L.paints.width, height: L.paints.height, data: words(L.paints.data) },
    looks: { width: L.looks.width, height: L.looks.height, data: words(L.looks.data) },
    places: { width: L.places.width, height: L.places.height, data: words(L.places.data) },
    decals: { width: L.decals.width, height: L.decals.height, rgba: bytes(L.decals.rgba) },
  })
  const mesh = (m) => ({ positions: floats(m.positions), normals: floats(m.normals), attrs: floats(m.attrs), bodies: floats(m.bodies), indices: words(m.indices), facade: m.facade ? floats(m.facade) : [] })
  const ground_id = pass.set_mesh('ground', mesh(data.meshes.ground))
  const thing_id = pass.set_mesh('thing', mesh(data.meshes.thing))
  const glow = new Float32Array(32)
  glow[3] = 1
  const bloom = new Float32Array(32 * 4)
  bloom[12] = 1, (bloom[13] = 0.9), (bloom[14] = 0.5), (bloom[15] = 1)
  const draws = [
    { mesh: ground_id, look: data.look },
    { mesh: thing_id, look: data.look, glow, bloom, matrix: Float32Array.from(data.place) },
  ]
  const style = { clear: [0.55, 0.7, 0.82], dither: 0.6, bloom: 4, lights: [{ pos: [2.6, 2.4, 1], radius: 6, intensity: 1.5 }] }
  const view = projection_of({ eye: [7, 4.5, -8], target: [0, 0.8, 0], fov: 0.8 }, W, H, 60)
  const target = pass.picture(W, H)
  gfx.begin_frame()
  let drew = pass.draw(target, view, draws, style)
  const volumes = Float32Array.of(-3, 1.2, 2, 1.1, VolumeKind.smoke, 3, 0.4, 0, 5, 1)
  if (volumes.length !== kVolumeFloats) throw new Error('volume floats')
  drew = pass.draw_volumes(target, view, volumes) && drew
  pass.set_particle_palette([[255, 120, 40], [255, 170, 60], [255, 220, 120], [255, 250, 220]], [['spark', [0, 4]]])
  const styles = new Float32Array(36 * 4)
  for (let i = 0; i < 32; i++) styles[i * 4] = 1, (styles[i * 4 + 1] = 0.8), (styles[i * 4 + 2] = 1)
  styles[128] = 0.12, (styles[129] = 0.2), (styles[130] = 0.4), (styles[131] = 1)
  const slots = []
  const f = Math.fround
  for (let i = 0; i < 8; i++) slots.push(f(f(2.3) + f(f(0.9) * ((i % 3) - 1))), f(f(3.1) + f(f(0.2) * i)), f(f(1.3) + f(0.5 * ((i % 2) - 0.5))), 0, 0, 0, 0, 20, 0, 0, 0, 0, 0, i * 30, 16, 0)
  const camera = {
    center: view.origin, right: view.right, up: view.up, forward: view.forward, pixels_per_metre: view.k, width: W, height: H,
    eye: view.origin, fov: 0.8, near: 0.05, far: 60, contract: true,
  }
  drew = pass.draw_particles(target, camera, { styles, ramps: ['spark'], slots: Float32Array.from(slots), count: 8, now: 1 }) && drew
  const sprite = gfx.create_texture({ width: 4, height: 4 })
  const checks = new Uint8Array(64)
  for (let i = 0; i < 16; i++) checks.set([((i ^ (i >> 2)) & 1) ? 240 : 30, 60, 200, 255], i * 4)
  gfx.update_texture(sprite, {}, checks)
  drew = pass.draw_sprites(target, [{ texture: sprite, x: 24, y: 24, w: 4, h: 4, depth: -900 }]) && drew
  // Shown on the page's canvas too, the way a game presents it.
  pass.present(target, gfx.default_target())
  gfx.end_frame()
  // What the canvas shows, copied in the same task (before the browser composites it away).
  const shown = document.createElement('canvas')
  shown.width = W, (shown.height = H)
  const c2d = shown.getContext('2d', { willReadFrequently: true })
  c2d.drawImage(canvas, 0, 0)
  const rgba = await pass.read(target)
  const on_screen = c2d.getImageData(0, 0, W, H).data
  let canvas_differing = 0
  for (let i = 0; i < on_screen.length; i += 4) if (on_screen[i] !== rgba[i] || on_screen[i + 1] !== rgba[i + 1] || on_screen[i + 2] !== rgba[i + 2]) canvas_differing++
  const stats = { ...pass.stats() }
  gfx.destroy(sprite)
  await gfx.finish()
  return { rgba, stats, drew, canvas_differing, errors: gfx.take_errors(), renderer: gfx.renderer() }
}

async function run() {
  const data = await (await fetch('scene.json')).json()
  const result = { width: W, height: H, user_agent: navigator.userAgent }
  for (const backend of ['webgl2', 'webgpu']) {
    const canvas = document.getElementById(backend)
    canvas.width = W, (canvas.height = H)
    const error = { message: '' }
    let gfx
    if (backend === 'webgl2') {
      gfx = make_webgl2_gfx(canvas, error)
      if (gfx) gfx.capture_programs(true)
    } else {
      gfx = await make_webgpu_gfx(canvas, { ahead, error })
    }
    if (!gfx) {
      result[backend] = { error: error.message }
      log(`${backend}: ${error.message}`)
      continue
    }
    const messages = []
    if (backend === 'webgpu') gfx.device.addEventListener('uncapturederror', (e) => { if (messages.length < 8) messages.push(e.error.message) })
    const t0 = performance.now()
    const r = await draw_frame(gfx, data, canvas)
    const ms = performance.now() - t0
    result[backend] = { renderer: r.renderer, drew: r.drew, errors: r.errors, canvas_differing: r.canvas_differing, messages, stats: r.stats, ms }
    if (backend === 'webgl2') {
      const missing = gfx.captured().map((p) => ahead[text_key_pair(p)] ? null : p).filter(Boolean)
      result.webgl2.programs = gfx.captured().length
      result.webgl2.missing_wgsl = missing.length
      if (missing.length) await post('/programs', JSON.stringify(missing))
    }
    log(`${backend}: ${r.renderer} drew ${r.drew} errors ${r.errors}${messages.length ? ' ' + messages[0] : ''} ${ms.toFixed(1)} ms`)
    if (r.rgba) await post(`/raw/${backend}`, r.rgba)
  }
  await post('/done', JSON.stringify(result))
}

const text_key_pair = (p) => text_key(p.vertex) + text_key(p.fragment)

run().catch((e) => {
  log('failed: ' + (e.stack ?? e))
  post('/fail', String(e.stack ?? e))
})
