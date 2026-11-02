// Hooks for editor-perf, installed only when the shell starts with KEEL_PERF=1. [private]
// They give the measuring script full-size surfaces to drive (a 1M-row table, a 5,000-node graph) and in-page timers,
// because a driver on the other side of IPC can't time a frame. The surfaces are the real kit components.
import { render } from 'weft/dom'
import { drawGraph, fitView, loadGraph, type GraphData, type View } from './node-canvas'
import { openTableFile, type TableSource } from './table-file'
import { VirtualTable, ROW, type TableControl } from './VirtualTable'

const nodeRequire = (window as any).require
const fs = () => nodeRequire('node:fs')
const raf = () => new Promise<number>((r) => requestAnimationFrame(r))
const pct = (a: number[], p: number) => { const s = [...a].sort((x, y) => x - y); return s[Math.min(s.length - 1, Math.floor((p / 100) * s.length))] }
const summary = (a: number[]) => ({ n: a.length, p50: pct(a, 50), p95: pct(a, 95), p99: pct(a, 99), max: Math.max(...a) })

let over: HTMLDivElement | null = null
let stopOver: (() => void) | null = null
let source: TableSource | null = null
let ctl: TableControl | null = null

function overlay(width: number, height: number) {
  close()
  over = document.createElement('div')
  over.className = 'kp-over'
  over.style.width = width + 'px'
  over.style.height = height + 'px'
  document.body.append(over)
  return over
}
function close() {
  stopOver?.()
  stopOver = null
  over?.remove()
  over = null
  source?.close()
  source = null
  ctl = null
}

/** Frame cadence and the work done in each frame, for a script that moves something once per frame. */
async function frames(count: number, step: (f: number) => void) {
  const work: number[] = [], gap: number[] = []
  let prev = await raf()
  for (let f = 0; f < count; f++) {
    const ts = await raf()
    gap.push(ts - prev)
    prev = ts
    const t = performance.now()
    step(f)
    work.push(performance.now() - t)
  }
  return { work, gap }
}

const api = {
  /** Opens a table file full-size over the page and waits for its first picture. */
  async openTable(file: string, width = 1200, height = 700) {
    const host = overlay(width, height)
    source = openTableFile(fs(), file)
    await new Promise<void>((resolve) => {
      stopOver = render(() => <VirtualTable source={source!} onReady={(c) => { ctl = c; resolve() }} />, host)
    })
    ctl!.tick()
    await raf()
    return { rows: source.rows, columns: source.columns.map((c) => c.name) }
  },
  /** What the open table shows after jumping to a row. */
  jump(row: number) {
    ctl!.scrollToRow(row)
    ctl!.tick()
    return ctl!.visible()
  },
  /** Column widths and scroll position of the open table. */
  state() {
    return { widths: ctl!.widths(), position: ctl!.position(), stats: ctl!.stats() }
  },
  /** Scrolls the open table with real wheel events, one per frame. phase 'fling' flings down then back, 'jump' lands on far rows. */
  async scroll(phase: 'fling' | 'jump', count: number) {
    const canvas = over!.querySelector('canvas')!
    ctl!.scrollToRow(phase === 'fling' ? 0 : 500000)
    ctl!.tick()
    const s0 = ctl!.stats()
    const wheel = (dy: number) => canvas.dispatchEvent(new WheelEvent('wheel', { deltaY: dy, bubbles: true, cancelable: true }))
    const r = await frames(count, (f) => {
      if (phase === 'fling') {
        // Speed swings between 440 and 4,000 px a frame (20 to 180 rows), down for two thirds of the run and then back up.
        const v = Math.round(4000 * (0.55 + 0.45 * Math.sin((2 * Math.PI * f) / 180)))
        wheel(f < (count * 2) / 3 ? v : -v)
      } else if (f % 3 === 0) {
        ctl!.scrollToRow(Math.floor(((f * 2654435761) >>> 0) % source!.rows)) // far rows, every page a miss
      }
      ctl!.tick()
    })
    const s1 = ctl!.stats()
    return { phase, work: summary(r.work), gap: summary(r.gap), reads: s1.reads - s0.reads, hits: s1.hits - s0.hits, readMs: s1.readMs - s0.readMs, draws: s1.draws - s0.draws, drawMs: s1.drawMs - s0.drawMs, position: ctl!.position(), rowPx: ROW }
  },

  /** Opens the 5,000-node graph over the page. */
  async openGraph(nodesFile: string, edgesFile: string, width = 1200, height = 700) {
    const host = overlay(width, height)
    const nodes = openTableFile(fs(), nodesFile), edges = openTableFile(fs(), edgesFile)
    const data = loadGraph(nodes, edges)
    nodes.close(); edges.close()
    const canvas = document.createElement('canvas')
    canvas.style.cssText = 'width:100%;height:100%;display:block'
    host.append(canvas)
    ;(host as any).graph = { canvas, data }
    return { nodes: data.count, edges: data.edges.length / 2, width, height }
  },
  /** Pans the graph one step a frame. 'fit' keeps every node in view; 'zoom' shows a part of it at a readable size. */
  async pan(mode: 'fit' | 'zoom', count: number) {
    const { canvas, data } = (over as any).graph as { canvas: HTMLCanvasElement; data: GraphData }
    const dpr = devicePixelRatio || 1, w = canvas.clientWidth, h = canvas.clientHeight
    canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr)
    const g = canvas.getContext('2d', { alpha: false })!
    g.setTransform(dpr, 0, 0, dpr, 0, 0)
    const base: View = mode === 'fit' ? fitView(data, w, h) : { x: data.bounds.x0 + 8000, y: data.bounds.y0 + 3000, scale: 0.35 }
    let drawn = 0
    const r = await frames(count, (f) => {
      const t = (2 * Math.PI * f) / 120
      // 3 px a frame at the peak in fit (a screen is ~1,200 px of 24,000), 40 world units in zoom.
      const v: View = { x: base.x + (mode === 'fit' ? 12 : 600) * Math.sin(t), y: base.y + (mode === 'fit' ? 8 : 300) * Math.cos(t * 0.7), scale: base.scale }
      drawn = drawGraph(g, data, v, w, h)
    })
    return { mode, drawn, work: summary(r.work), gap: summary(r.gap) }
  },

  /** Time from a view key press until the second frame after it starts, for each view in turn. Includes the wait for frames. */
  async openPanels(cycles: number, settle = 260) {
    const keys = ['1', '2', '3', '4', '5', '6', '7', '8']
    const ms: number[] = []
    for (let c = 0; c <= cycles; c++) {
      for (const key of keys) {
        const t = performance.now()
        document.body.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true }))
        await raf()
        await raf()
        if (c) ms.push(performance.now() - t) // the first cycle builds each view's layout for the first time
        await new Promise((r) => setTimeout(r, settle)) // the panels' glide finishes before the next press
      }
    }
    document.body.dispatchEvent(new KeyboardEvent('keydown', { key: '1', bubbles: true }))
    return summary(ms)
  },
  close,
  /** Display refresh: median gap of idle frames. */
  async refresh() {
    const gaps: number[] = []
    let prev = await raf()
    for (let i = 0; i < 60; i++) { const ts = await raf(); gaps.push(ts - prev); prev = ts }
    return pct(gaps, 50)
  },
}

export type Probe = typeof api
export function install() {
  ;(window as any).__keelPerf = api
}
