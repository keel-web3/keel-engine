// Inserted only into a capture build's temporary page, never a shipped page.
async function capture_frames() {
  const request = await fetch('/capture-request').then(r => r.json())
  const got = await ready()
  const backend = { requested: 'webgl2', gpu: typeof got?.gpu === 'string' ? got.gpu : 'unknown' }
  for (const key of ['backend', 'renderer', 'fell_back']) if (typeof got?.[key] === 'string') backend[key] = got[key]
  const run = request.inputData ?? { seed: request.seed ?? 7, frames: request.at.at(-1), inputs: [] }
  if (run.schema && run.schema !== 'molten-replay@1') throw new Error('unsupported input schema')
  if (!Number.isInteger(run.frames) || run.frames < request.at.at(-1) || !Array.isArray(run.inputs)) throw new Error('input ends before requested tick or has invalid inputs')
  const player = new Player(game, run, [], () => {})
  const frames = []
  for (const tick of request.at) {
    while (player.g.frame < tick) {
      player.step()
      if (player.g.bad) throw new Error(player.g.bad)
      if (player.g.failures) throw new Error('game checks failed during capture')
    }
    let source
    if (paint.view?.draw && paint.view?.picture && paint.frame_of && paint.gfx?.read_rgba8) {
      const level = Number(params.get('level') ?? 2)
      paint.view.draw(paint.frame_of(player.g), request.width, request.height, true, level)
      await paint.gfx.finish()
      const rgba = await paint.gfx.read_rgba8(paint.view.picture(), true)
      if (!rgba || rgba.length !== request.width * request.height * 4) throw new Error('sized host readback returned the wrong dimensions')
      source = document.createElement('canvas')
      source.width = request.width; source.height = request.height
      source.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(rgba.buffer, rgba.byteOffset, rgba.byteLength), request.width, request.height), 0, 0)
    } else if (paint.shot) {
      if (request.width !== 1280 || request.height !== 720) throw new Error('host exposes only fixed 1280x720 settled capture')
      const rgba = await paint.shot(player.g)
      if (!rgba || rgba.length !== 1280 * 720 * 4) throw new Error('host readback returned the wrong dimensions')
      source = document.createElement('canvas')
      source.width = 1280; source.height = 720
      source.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(rgba.buffer, rgba.byteOffset, rgba.byteLength), 1280, 720), 0, 0)
    } else {
      game.draw(player.g.w)
      paint(player.g)
      await paint.gfx?.finish?.()
      source = document.getElementById('view') ?? view
      if (source.width !== request.width || source.height !== request.height) throw new Error(`host has no sized capture API; its raster is ${source.width}x${source.height}`)
    }
    frames.push({ tick, image: source.toDataURL('image/png'), camera: null, objects: [], visibility: 'unknown', errors: [], renderWidth: source.width, renderHeight: source.height, scaled: false })
  }
  await fetch('/capture-result', { method: 'POST', body: JSON.stringify({ ok: true, frames, backend }) })
}
