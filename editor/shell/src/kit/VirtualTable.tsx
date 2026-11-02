// A dense table for any number of rows. It draws one canvas and reads only the pages on screen. [private]
// Rows are 22 px. Scrolling is the table's own (wheel, keys, drag the bar), so the picture never lags a native scroller
// and a million rows are not limited by how tall a browser lets an element be.
import { onMount, untrack } from 'weft'
import { interval } from 'weft/browser'
import type { Cells, ColType, TableSource } from './table-file'
import './kit.css'

export const ROW = 22
export const PAGE = 256
const KEEP = 64 // pages held. 64 x 256 rows is 16k rows of strings
const BAR = 10
const GRAB = 4 // px either side of a column border that grabs it
const WIDTHS: Record<ColType, number> = { i32: 90, i64: 140, f32: 90, f64: 110, utf8: 190 }

export type TableControl = {
  /** Measures the box and draws now if anything changed. The table calls this every frame while it is busy. */
  tick(): void
  scrollBy(dx: number, dy: number): void
  scrollToRow(row: number): void
  /** Which rows are drawn and what they say: the cells of the pages behind the picture. */
  visible(): { first: number; count: number; cells: string[][] }
  position(): { top: number; left: number; max: number }
  widths(): number[]
  stats(): { reads: number; hits: number; readMs: number; draws: number; drawMs: number; cached: number }
}

const text = (type: ColType, v: number | bigint | string) => {
  if (type === 'utf8') return v as string
  if (type === 'f32' || type === 'f64') return (v as number).toFixed(2)
  return String(v)
}

/** A canvas sized to its box in the pixels of the window it is in, which isn't always the main window. */
function fitIn(c: HTMLCanvasElement, dpr: number) {
  const w = c.clientWidth, h = c.clientHeight
  if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr) }
  const g = c.getContext('2d', { alpha: false })!
  g.setTransform(dpr, 0, 0, dpr, 0, 0)
  return g
}

export function VirtualTable(props: { source: TableSource; onReady?: (c: TableControl) => void }) {
  // A table's source is fixed for the life of the table: open another source with another table.
  const { source, onReady } = untrack(() => props)
  let root: HTMLDivElement | undefined, canvas: HTMLCanvasElement | undefined
  const cols = source.columns
  const widths = cols.map((c) => WIDTHS[c.type])
  const cache = new Map<number, string[][]>()
  let W = 0, H = 0, D = 0, top = 0, left = 0, selected = -1
  let dirty = true, raf = 0, idle = 0, lastFrame = 0
  let drag: null | { kind: 'bar'; at: number; top: number } | { kind: 'col'; i: number; at: number; w: number } = null
  let shown = { first: 0, count: 0 }
  const stats = { reads: 0, hits: 0, readMs: 0, draws: 0, drawMs: 0 }
  let c = { bg: '#08090b', zebra: '#0c0d10', head: '#1b1e23', line: '#2a2e35', tx: '#f2f3f5', tx2: '#a0a6b1', tx3: '#7b818c', hit: '#4553e62e', ac: '#8d9bff', font: '11px monospace' }
  let charW = 6.6

  const body = () => Math.max(0, H - ROW)
  const maxTop = () => Math.max(0, source.rows * ROW - body())
  const totalW = () => widths.reduce((a, b) => a + b, 0)
  const maxLeft = () => Math.max(0, totalW() - (W - BAR))
  const win = () => canvas?.ownerDocument.defaultView || window

  function page(p: number) {
    let pg = cache.get(p)
    if (pg) { stats.hits++; cache.delete(p); cache.set(p, pg); return pg }
    const t = performance.now()
    const raw: Cells[] = source.read(p * PAGE, PAGE)
    pg = raw.map((cells, k) => {
      const out = new Array<string>(cells.length)
      for (let i = 0; i < cells.length; i++) out[i] = text(cols[k].type, cells[i] as any)
      return out
    })
    stats.reads++
    stats.readMs += performance.now() - t
    cache.set(p, pg)
    if (cache.size > KEEP) cache.delete(cache.keys().next().value!)
    return pg
  }

  function colors() {
    const s = getComputedStyle(canvas!)
    const v = (n: string, d: string) => s.getPropertyValue(n).trim() || d
    c = { bg: v('--sunk', c.bg), zebra: v('--page', c.zebra), head: v('--raise', c.head), line: v('--line', c.line), tx: v('--tx', c.tx), tx2: v('--tx2', c.tx2), tx3: v('--tx3', c.tx3), hit: v('--acs', c.hit), ac: v('--ac2', c.ac), font: `11px ${v('--mono', 'monospace')}` }
    const g = canvas!.getContext('2d')!
    g.font = c.font
    charW = g.measureText('0').width || 6.6
  }

  function draw() {
    const t0 = performance.now()
    const g = fitIn(canvas!, D)
    g.fillStyle = c.bg
    g.fillRect(0, 0, W, H)
    g.font = c.font
    g.textBaseline = 'middle'
    const first = Math.floor(top / ROW), off = top - first * ROW
    const n = Math.max(0, Math.min(Math.ceil((body() + off) / ROW), source.rows - first))
    shown = { first, count: n }
    const pages: string[][][] = []
    for (let p = Math.floor(first / PAGE); p <= Math.floor((first + n - 1) / PAGE); p++) pages.push(page(p))
    const p0 = Math.floor(first / PAGE)
    // Row shading first, so the text goes over it in one pass per column.
    for (let r = 0; r < n; r++) {
      const row = first + r, y = ROW + r * ROW - off
      if (row === selected) { g.fillStyle = c.hit; g.fillRect(0, y, W - BAR, ROW) }
      else if (row & 1) { g.fillStyle = c.zebra; g.fillRect(0, y, W - BAR, ROW) }
    }
    g.save()
    g.beginPath()
    g.rect(0, ROW, W - BAR, H - ROW)
    g.clip()
    let x = -left
    for (let k = 0; k < cols.length; k++) {
      const w = widths[k]
      if (x + w > 0 && x < W) {
        const num = cols[k].type !== 'utf8', room = Math.max(1, Math.floor((w - 16) / charW))
        g.fillStyle = k === 0 ? c.tx3 : c.tx
        g.textAlign = num ? 'right' : 'left'
        const tx = num ? x + w - 8 : x + 8
        for (let r = 0; r < n; r++) {
          const row = first + r
          let s = pages[Math.floor(row / PAGE) - p0][k][row % PAGE]
          if (s.length > room) s = s.slice(0, room - 1) + '…'
          g.fillText(s, tx, ROW + r * ROW - off + ROW / 2 + 0.5)
        }
      }
      x += w
    }
    g.restore()
    // Header
    g.fillStyle = c.head
    g.fillRect(0, 0, W, ROW)
    g.fillStyle = c.line
    g.fillRect(0, ROW - 1, W, 1)
    g.save()
    g.beginPath()
    g.rect(0, 0, W - BAR, ROW)
    g.clip()
    x = -left
    g.fillStyle = c.tx2
    for (let k = 0; k < cols.length; k++) {
      const num = cols[k].type !== 'utf8'
      g.textAlign = num ? 'right' : 'left'
      g.fillStyle = c.tx2
      g.fillText(cols[k].name, num ? x + widths[k] - 8 : x + 8, ROW / 2 + 0.5)
      x += widths[k]
      g.fillStyle = drag?.kind === 'col' && drag.i === k ? c.ac : c.line
      g.fillRect(x - 1, 4, 1, ROW - 8)
    }
    g.restore()
    // Scroll bar
    const total = source.rows * ROW, view = body()
    if (total > view && view > 0) {
      const len = Math.max(24, (view * view) / total), at = ROW + (top / (total - view)) * (view - len)
      g.fillStyle = drag?.kind === 'bar' ? c.tx3 : c.line
      g.fillRect(W - BAR + 2, at, BAR - 4, len)
    }
    stats.draws++
    stats.drawMs += performance.now() - t0
  }

  /** Measures first, because a box can change size without any event reaching here (a window it was moved to). */
  function tick() {
    const cv = canvas!, dpr = win().devicePixelRatio || 1
    const w = cv.clientWidth, h = cv.clientHeight
    if (w !== W || h !== H || dpr !== D) {
      W = w; H = h; D = dpr
      colors()
      top = Math.min(top, maxTop()); left = Math.min(left, maxLeft())
      dirty = true
    }
    if (!dirty || !W || !H) return
    dirty = false
    draw()
  }

  function frame() {
    raf = 0
    lastFrame = performance.now()
    tick()
    idle = dirty && W && H ? 0 : idle + 1 // a hidden table is not busy; the watchdog wakes it when it shows
    if (idle < 20) schedule()
  }
  function schedule() {
    if (!raf && canvas) raf = win().requestAnimationFrame(frame)
  }
  function kick() {
    idle = 0
    schedule()
  }
  const invalidate = () => { dirty = true; kick() }

  function scrollBy(dx: number, dy: number) {
    const t = Math.max(0, Math.min(maxTop(), Math.round(top + dy))), l = Math.max(0, Math.min(maxLeft(), Math.round(left + dx)))
    if (t !== top || l !== left) { top = t; left = l; invalidate() }
  }

  const where = (e: PointerEvent) => {
    const r = canvas!.getBoundingClientRect()
    return { x: e.clientX - r.left, y: e.clientY - r.top }
  }
  const borderAt = (x: number) => {
    let at = -left
    for (let k = 0; k < cols.length; k++) {
      at += widths[k]
      if (Math.abs(x - at) <= GRAB) return k
    }
    return -1
  }

  function onWheel(e: WheelEvent) {
    e.preventDefault()
    const unit = e.deltaMode === 1 ? ROW : e.deltaMode === 2 ? body() : 1
    let dx = e.deltaX * unit, dy = e.deltaY * unit
    if (e.shiftKey && !dx) { dx = dy; dy = 0 }
    scrollBy(dx, dy)
  }
  function onPointerDown(e: PointerEvent) {
    const { x, y } = where(e)
    canvas!.focus()
    const view = body(), total = source.rows * ROW
    if (x >= W - BAR && total > view) {
      const len = Math.max(24, (view * view) / total), at = ROW + (top / (total - view)) * (view - len)
      if (y < at || y > at + len) scrollBy(0, (y < at ? -1 : 1) * view)
      else drag = { kind: 'bar', at: y, top }
    } else if (y < ROW) {
      const k = borderAt(x)
      if (k >= 0) drag = { kind: 'col', i: k, at: x, w: widths[k] }
    } else {
      selected = Math.floor((top + y - ROW) / ROW)
      if (selected >= source.rows) selected = -1
    }
    if (drag) canvas!.setPointerCapture(e.pointerId)
    invalidate()
  }
  function onPointerMove(e: PointerEvent) {
    const { x, y } = where(e)
    if (!drag) { canvas!.style.cursor = y < ROW && borderAt(x) >= 0 ? 'var(--c-ew)' : ''; return }
    if (drag.kind === 'bar') {
      const view = body(), total = source.rows * ROW, len = Math.max(24, (view * view) / total)
      const t = drag.top + ((y - drag.at) / (view - len)) * (total - view)
      top = Math.max(0, Math.min(maxTop(), Math.round(t)))
    } else {
      widths[drag.i] = Math.max(40, Math.round(drag.w + x - drag.at))
      left = Math.min(left, maxLeft())
    }
    invalidate()
  }
  function onPointerUp(e: PointerEvent) {
    if (!drag) return
    drag = null
    canvas!.releasePointerCapture(e.pointerId)
    invalidate()
  }
  function onKeyDown(e: KeyboardEvent) {
    const page = body()
    const by: Record<string, [number, number]> = { ArrowDown: [0, ROW], ArrowUp: [0, -ROW], PageDown: [0, page - ROW], PageUp: [0, -(page - ROW)], ArrowRight: [40, 0], ArrowLeft: [-40, 0] }
    if (by[e.key]) scrollBy(...by[e.key])
    else if (e.key === 'Home') scrollBy(0, -top)
    else if (e.key === 'End') scrollBy(0, maxTop())
    else return
    e.preventDefault()
  }

  const control: TableControl = {
    tick,
    scrollBy,
    scrollToRow: (row) => scrollBy(0, Math.max(0, Math.min(source.rows - 1, row)) * ROW - top),
    visible() {
      const cells: string[][] = []
      for (let r = 0; r < shown.count; r++) {
        const row = shown.first + r, pg = cache.get(Math.floor(row / PAGE))
        cells.push(pg ? pg.map((col) => col[row % PAGE]) : [])
      }
      return { first: shown.first, count: shown.count, cells }
    },
    position: () => ({ top, left, max: maxTop() }),
    widths: () => widths.slice(),
    stats: () => ({ ...stats, cached: cache.size }),
  }

  onMount(() => {
    // A resize observer can miss a box that moved into another window, so the frame re-measures too.
    // This wakes the frame loop if it stopped, or if the window it was waiting on went away.
    const ro = new ResizeObserver(kick)
    ro.observe(root!)
    const stop = interval(250, () => {
      if (raf && performance.now() - lastFrame > 500) raf = 0
      kick()
    })
    onReady?.(control)
    kick()
    return () => { ro.disconnect(); stop(); if (raf) win().cancelAnimationFrame(raf); raf = 0; canvas = undefined }
  })

  return (
    <div class="vt" ref={root}>
      <canvas ref={canvas} tabIndex={0} aria-label="Table"
        onWheel={onWheel} onPointerDown={onPointerDown} onPointerMove={onPointerMove} onPointerUp={onPointerUp} onPointerCancel={onPointerUp} onKeyDown={onKeyDown} />
    </div>
  )
}
