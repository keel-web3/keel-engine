// A node graph drawn from flat arrays, one pass for all nodes and one for all wires. [private]
// This is the 5,000-node pan harness for editor-perf. The Flow view's own graph is small DOM; this is the surface E6 builds on.
import type { TableSource } from './table-file'

export type GraphData = {
  count: number
  x: Float32Array; y: Float32Array; w: Float32Array; h: Float32Array
  kind: Uint8Array
  edges: Int32Array // pairs: from, to
  bounds: { x0: number; y0: number; x1: number; y1: number }
}
export type View = { x: number; y: number; scale: number } // world point at the box's top left, and px per world unit

const KIND_COLORS = ['#4553e6', '#ff5f79', '#ffd479', '#8d9bff', '#7b818c', '#ff704d', '#3b404a', '#a0a6b1']

const col = (t: TableSource, name: string) => {
  const i = t.columns.findIndex((c) => c.name === name)
  if (i < 0) throw new Error(`table has no column ${name}`)
  return t.read(0, t.rows)[i]
}

/** Loads nodes and edges whole: 5,000 nodes is a few hundred KB. */
export function loadGraph(nodes: TableSource, edges: TableSource): GraphData {
  const x = Float32Array.from(col(nodes, 'x') as Float32Array), y = Float32Array.from(col(nodes, 'y') as Float32Array)
  const w = Float32Array.from(col(nodes, 'w') as Float32Array), h = Float32Array.from(col(nodes, 'h') as Float32Array)
  const kinds = col(nodes, 'kind') as string[], names = [...new Set(kinds)].sort()
  const kind = Uint8Array.from(kinds, (k) => names.indexOf(k) & 7)
  const a = col(edges, 'a') as Int32Array, b = col(edges, 'b') as Int32Array
  const e = new Int32Array(a.length * 2)
  for (let i = 0; i < a.length; i++) { e[i * 2] = a[i]; e[i * 2 + 1] = b[i] }
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
  for (let i = 0; i < x.length; i++) { x0 = Math.min(x0, x[i]); y0 = Math.min(y0, y[i]); x1 = Math.max(x1, x[i] + w[i]); y1 = Math.max(y1, y[i] + h[i]) }
  return { count: x.length, x, y, w, h, kind, edges: e, bounds: { x0, y0, x1, y1 } }
}

/** The view that shows the whole graph in a box. */
export function fitView(d: GraphData, w: number, h: number): View {
  const { x0, y0, x1, y1 } = d.bounds
  const scale = Math.min(w / (x1 - x0), h / (y1 - y0)) * 0.96
  return { x: x0 - (w / scale - (x1 - x0)) / 2, y: y0 - (h / scale - (y1 - y0)) / 2, scale }
}

/** Draws what is in view. Nodes of one kind share one fill and wires share one stroke. Returns how many nodes it drew. */
export function drawGraph(g: CanvasRenderingContext2D, d: GraphData, v: View, w: number, h: number) {
  g.fillStyle = '#08090b'
  g.fillRect(0, 0, w, h)
  const s = v.scale, vx1 = v.x + w / s, vy1 = v.y + h / s
  g.strokeStyle = '#3b404a'
  g.lineWidth = 1
  g.beginPath()
  const e = d.edges
  for (let i = 0; i < e.length; i += 2) {
    const a = e[i], b = e[i + 1]
    const ax = d.x[a] + d.w[a], ay = d.y[a] + d.h[a] / 2, bx = d.x[b], by = d.y[b] + d.h[b] / 2
    if ((ax < v.x && bx < v.x) || (ax > vx1 && bx > vx1) || (ay < v.y && by < v.y) || (ay > vy1 && by > vy1)) continue
    g.moveTo((ax - v.x) * s, (ay - v.y) * s)
    g.lineTo((bx - v.x) * s, (by - v.y) * s)
  }
  g.stroke()
  let drawn = 0
  for (let k = 0; k < 8; k++) {
    g.fillStyle = KIND_COLORS[k]
    g.beginPath()
    for (let i = 0; i < d.count; i++) {
      if (d.kind[i] !== k) continue
      const x = d.x[i], y = d.y[i]
      if (x > vx1 || y > vy1 || x + d.w[i] < v.x || y + d.h[i] < v.y) continue
      g.rect((x - v.x) * s, (y - v.y) * s, Math.max(1, d.w[i] * s), Math.max(1, d.h[i] * s))
      drawn++
    }
    g.fill()
  }
  return drawn
}
