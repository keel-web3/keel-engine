import { onMount } from 'weft'
import { fit } from './canvas'

/** What each node does. `command` goes to the engine when the node runs. */
export const nodeTypes = [
  { name: 'Spawn', color: '#4553e6', command: 'scene.get' },
  { name: 'Move', color: '#8d9bff', command: 'scene.set' },
  { name: 'Capture', color: '#ffd479', command: 'capture.frame' },
]

const count = 5000
// Flat arrays: the graph never touches the DOM per node.
export const graph = { xs: new Float32Array(count), ys: new Float32Array(count), kinds: new Uint8Array(count), links: new Int32Array(count) }
for (let i = 0; i < count; i++) {
  graph.xs[i] = (i % 100) * 150
  graph.ys[i] = Math.floor(i / 100) * 70
  graph.kinds[i] = i % nodeTypes.length
  graph.links[i] = i ? i - 1 - (i % 3 === 0 ? 2 : 0) : 0
}

export function Graph() {
  let c: HTMLCanvasElement | undefined
  let px = 20, py = 20, zoom = 0.6, dirty = true, drag = false
  const paint = () => {
    const { g, w, h } = fit(c!)
    g.fillStyle = '#0c0d10'; g.fillRect(0, 0, w, h)
    const nw = 120 * zoom, nh = 44 * zoom
    g.strokeStyle = '#3b404a'; g.lineWidth = 1; g.beginPath()
    for (let i = 1; i < count; i++) {
      const x = graph.xs[i] * zoom + px, y = graph.ys[i] * zoom + py
      if (x < -nw * 2 || y < -nh * 2 || x > w + nw || y > h + nh) continue
      const l = graph.links[i]
      g.moveTo(graph.xs[l] * zoom + px + nw, graph.ys[l] * zoom + py + nh / 2)
      g.lineTo(x, y + nh / 2)
    }
    g.stroke()
    g.font = `${Math.max(8, 11 * zoom)}px "Keel Text", system-ui`
    for (let i = 0; i < count; i++) {
      const x = graph.xs[i] * zoom + px, y = graph.ys[i] * zoom + py
      if (x < -nw || y < -nh || x > w || y > h) continue
      g.fillStyle = '#1b1e23'; g.fillRect(x, y, nw, nh)
      const t = nodeTypes[graph.kinds[i]]
      g.fillStyle = t.color; g.fillRect(x, y, nw, 3)
      if (zoom > 0.35) { g.fillStyle = '#a0a6b1'; g.fillText(t.name, x + 6, y + 18 * zoom) }
    }
  }
  onMount(() => {
    let id = 0
    const tick = () => { if (dirty) { dirty = false; paint() } id = requestAnimationFrame(tick) }
    id = requestAnimationFrame(tick)
    ;(window as any).__graph = { pan(dx: number, dy: number) { px += dx; py += dy; dirty = true }, zoom(f: number) { zoom *= f; dirty = true } }
    return () => cancelAnimationFrame(id)
  })
  return (
    <canvas class="fill" ref={c} data-testid="Graph"
      onPointerDown={() => { drag = true }} onPointerUp={() => { drag = false }}
      onPointerMove={(e: PointerEvent) => { if (drag) { px += e.movementX; py += e.movementY; dirty = true } }}
      onWheel={(e: WheelEvent) => { zoom = Math.max(0.1, Math.min(2, zoom * (e.deltaY < 0 ? 1.1 : 0.9))); dirty = true }} />
  )
}
