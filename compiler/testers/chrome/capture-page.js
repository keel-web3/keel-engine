// Inserted only into a capture build's temporary page, never a shipped page.
async function capture_frames() {
  const request = await fetch('/capture-request').then(r => r.json())
  await ready()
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
    game.draw(player.g.w)
    paint(player.g)
    await paint.gfx?.finish?.()
    let source = document.getElementById('view') ?? view
    if (paint.shot) {
      const rgba = await paint.shot(player.g)
      source = document.createElement('canvas')
      source.width = 1280; source.height = 720
      source.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(rgba.buffer, rgba.byteOffset, rgba.byteLength), 1280, 720), 0, 0)
    }
    if (!source.width || !source.height) throw new Error('browser host has no drawable canvas')
    const image = document.createElement('canvas')
    image.width = request.width; image.height = request.height
    image.getContext('2d').drawImage(source, 0, 0, request.width, request.height)
    frames.push({ tick, image: image.toDataURL('image/png'), camera: null, objects: [], visibility: 'unknown', errors: [], renderWidth: source.width, renderHeight: source.height, scaled: source.width !== request.width || source.height !== request.height })
  }
  await fetch('/capture-result', { method: 'POST', body: JSON.stringify({ ok: true, frames }) })
}
