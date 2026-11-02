import { onMount } from 'weft'
import { ipc } from './store'

/** The dock is a tree of splits, panes of tabs and the fixed viewport. Saved layouts come in E2. */
type Pane = { kind: 'pane'; id: string; tabs: string[]; active: string }
type View = { kind: 'view' }
type Split = { kind: 'split'; dir: 'row' | 'col'; kids: Node[]; grow: number[] }
type Node = Pane | View | Split
type Side = 'left' | 'right' | 'top' | 'bottom'
type Rect = { x: number; y: number; w: number; h: number }
type Target = { rect: Rect } & ({ kind: 'float' } | { kind: 'edge'; side: Side } | { kind: 'side'; leaf: Pane | View; side: Side } | { kind: 'tab'; pane: Pane; at: number })
type Float = { pane: Pane; win: Window; body: HTMLElement; closing?: boolean }

const pane = (id: string, tabs: string[]): Pane => ({ kind: 'pane', id, tabs, active: tabs[0] })
const left = pane('left', ['Scene']), bottom = pane('bottom', ['Timeline', 'Graph']), right = pane('right', ['Inspector'])
let root: Node = { kind: 'split', dir: 'row', grow: [0.19, 0.59, 0.22], kids: [left, { kind: 'split', dir: 'col', grow: [0.75, 0.25], kids: [{ kind: 'view' }, bottom] }, right] }
let floats: Float[] = []
let host: HTMLDivElement
let nextId = 0
const panels = new Map<string, HTMLElement>()
const home = new Map<string, Pane>() // where a floating tab came from
const leaves = new WeakMap<Element, Pane | View>()
const MIN = 90, EDGE = 24, SIDE = 0.28

const moved = () => window.dispatchEvent(new Event('dock-moved'))

function hasPane(n: Node, p: Pane): boolean {
  return n === p || (n.kind === 'split' && n.kids.some((k) => hasPane(k, p)))
}

/** Removes a pane and folds any split left with one child. */
function prune(n: Node, p: Pane): Node {
  if (n.kind !== 'split') return n
  const keep = n.kids.map((k, i) => ({ k: prune(k, p), g: n.grow[i] })).filter((e) => e.k !== p)
  if (keep.length === 1) return keep[0].k
  return { ...n, kids: keep.map((e) => e.k), grow: keep.map((e) => e.g) }
}

function replace(n: Node, from: Node, to: Node): Node {
  if (n === from) return to
  if (n.kind !== 'split') return n
  return { ...n, kids: n.kids.map((k) => replace(k, from, to)) }
}

function findParent(n: Node, leaf: Node): Split | null {
  if (n.kind !== 'split') return null
  return n.kids.includes(leaf) ? n : n.kids.map((k) => findParent(k, leaf)).find(Boolean) ?? null
}

const dirOf = (s: Side) => (s === 'left' || s === 'right' ? 'row' : 'col')
const before = (s: Side) => s === 'left' || s === 'top'

function dockBeside(leaf: Pane | View, side: Side, add: Pane) {
  const dir = dirOf(side), parent = findParent(root, leaf)
  if (parent?.dir === dir) {
    const i = parent.kids.indexOf(leaf), half = parent.grow[i] / 2
    parent.grow[i] = half
    parent.kids.splice(before(side) ? i : i + 1, 0, add)
    parent.grow.splice(before(side) ? i : i + 1, 0, half)
    return
  }
  root = replace(root, leaf, { kind: 'split', dir, kids: before(side) ? [add, leaf] : [leaf, add], grow: [0.5, 0.5] })
}

function dockEdge(side: Side, add: Pane) {
  const dir = dirOf(side), share = 0.24
  if (root.kind === 'split' && root.dir === dir) {
    const sum = root.grow.reduce((a, b) => a + b, 0), g = (sum * share) / (1 - share)
    before(side) ? (root.kids.unshift(add), root.grow.unshift(g)) : (root.kids.push(add), root.grow.push(g))
    return
  }
  root = { kind: 'split', dir, kids: before(side) ? [add, root] : [root, add], grow: before(side) ? [share, 1 - share] : [1 - share, share] }
}

/** Takes a tab out of its pane, and clears the pane away if that was its last. */
function takeTab(from: Pane, tab: string) {
  from.tabs = from.tabs.filter((t) => t !== tab)
  if (from.active === tab) from.active = from.tabs[0] ?? ''
  if (from.tabs.length) return
  const f = floats.find((x) => x.pane === from)
  if (f) { f.closing = true; floats = floats.filter((x) => x !== f); f.win.close() } else root = prune(root, from)
}

function apply(t: Target, tab: string, from: Pane, at: { x: number; y: number }) {
  if (t.kind === 'float') {
    if (floats.some((f) => f.pane === from) && from.tabs.length === 1) { floats.find((f) => f.pane === from)!.win.moveTo(at.x - 60, at.y - 12); return }
    float(tab, from, at)
    return
  }
  const old = from.tabs.indexOf(tab)
  takeTab(from, tab)
  if (t.kind === 'tab') {
    const i = t.pane === from && old < t.at ? t.at - 1 : t.at
    t.pane.tabs.splice(Math.min(i, t.pane.tabs.length), 0, tab)
    t.pane.active = tab
  } else {
    const add = pane(`p${++nextId}`, [tab])
    t.kind === 'edge' ? dockEdge(t.side, add) : dockBeside(t.leaf, t.side, add)
  }
  render()
}

/** Tears a tab off into a real window. Same page, so the panel keeps its state and its work. */
function float(tab: string, from: Pane, at: { x: number; y: number }) {
  const size = panels.get(tab)!.getBoundingClientRect()
  const w = Math.max(320, size.width), h = Math.max(240, size.height + 26)
  home.set(tab, from)
  takeTab(from, tab)
  const win = window.open('about:blank', '', `popup,width=${Math.round(w)},height=${Math.round(h)},left=${Math.round(at.x - 60)},top=${Math.round(at.y - 12)}`)!
  win.document.title = tab
  for (const a of Array.from(document.documentElement.attributes)) win.document.documentElement.setAttribute(a.name, a.value)
  for (const s of Array.from(document.querySelectorAll<HTMLElement>('link[rel=stylesheet],style'))) {
    const c = s.cloneNode(true) as HTMLLinkElement
    if (c.tagName === 'LINK') c.href = (s as HTMLLinkElement).href
    win.document.head.append(c)
  }
  win.document.body.classList.add('floating')
  const entry: Float = { pane: pane(`f${++nextId}`, [tab]), win, body: win.document.body }
  floats.push(entry)
  win.addEventListener('pagehide', () => {
    if (entry.closing) return
    floats = floats.filter((f) => f !== entry)
    for (const t of entry.pane.tabs) dockHome(t)
    render()
  })
  render()
}

function dockHome(tab: string) {
  const p = home.get(tab)
  if (p && hasPane(root, p)) { p.tabs.push(tab); p.active = tab } else dockEdge('right', pane(`p${++nextId}`, [tab]))
}

const edgeRect = (side: Side, b: Rect): Rect => {
  const w = Math.min(320, b.w * 0.25), h = Math.min(240, b.h * 0.3)
  if (side === 'left') return { ...b, w }
  if (side === 'right') return { ...b, x: b.x + b.w - w, w }
  if (side === 'top') return { ...b, h }
  return { ...b, y: b.y + b.h - h, h }
}
const sideRect = (side: Side, b: Rect): Rect => dirOf(side) === 'row'
  ? { ...b, x: side === 'left' ? b.x : b.x + b.w / 2, w: b.w / 2 }
  : { ...b, y: side === 'top' ? b.y : b.y + b.h / 2, h: b.h / 2 }
const box = (e: Element): Rect => { const r = e.getBoundingClientRect(); return { x: r.left, y: r.top, w: r.width, h: r.height } }

/** What a drop here would do. Null means nothing would change. */
function targetAt(x: number, y: number, from: Pane, tab: string): Target | null {
  const b = box(host), sole = from.tabs.length === 1
  if (x < b.x || y < b.y || x > b.x + b.w || y > b.y + b.h) return { kind: 'float', rect: { x, y, w: 0, h: 0 } }
  const inStrip = Array.from(host.querySelectorAll('.tabstrip')).some((t) => { const q = box(t); return x >= q.x && x <= q.x + q.w && y >= q.y && y <= q.y + q.h })
  const gaps: [number, Side][] = [[x - b.x, 'left'], [b.x + b.w - x, 'right'], [y - b.y, 'top'], [b.y + b.h - y, 'bottom']]
  const near = gaps.sort((p, q) => p[0] - q[0])[0]
  if (near[0] < EDGE && !inStrip) return { kind: 'edge', side: near[1], rect: edgeRect(near[1], b) }
  for (const el of Array.from(host.querySelectorAll('[data-leaf]'))) {
    const r = box(el)
    if (x < r.x || y < r.y || x > r.x + r.w || y > r.y + r.h) continue
    const leaf = leaves.get(el)!
    if (leaf.kind === 'pane') {
      const strip = el.querySelector('.tabstrip')!
      if (y <= box(strip).y + box(strip).h) {
        const tabs = Array.from(strip.children)
        const at = tabs.findIndex((t) => { const q = box(t); return x < q.x + q.w / 2 })
        return leaf === from && sole ? null : { kind: 'tab', pane: leaf, at: at < 0 ? tabs.length : at, rect: r }
      }
    }
    const fx = (x - r.x) / r.w, fy = (y - r.y) / r.h
    const sides: [number, Side][] = [[fx, 'left'], [1 - fx, 'right'], [fy, 'top'], [1 - fy, 'bottom']]
    const side = sides.sort((p, q) => p[0] - q[0])[0]
    if (leaf.kind === 'view' || side[0] < SIDE) {
      if (leaf === from && sole) return null
      return { kind: 'side', leaf, side: side[1], rect: sideRect(side[1], r) }
    }
    if (leaf === from) return null
    return { kind: 'tab', pane: leaf as Pane, at: (leaf as Pane).tabs.length, rect: r }
  }
  return null
}

let lastTap = { tab: '', at: 0 }

function tabDown(e: PointerEvent, tab: string, from: Pane) {
  if (e.button !== 0) return
  e.preventDefault()
  const el = e.currentTarget as HTMLElement
  el.setPointerCapture(e.pointerId)
  const sx = e.screenX, sy = e.screenY
  let live = false, offset = { x: 0, y: 0 }, target: Target | null = null
  const here = (m: PointerEvent) => (m.view === window ? { x: m.clientX, y: m.clientY } : { x: m.screenX - offset.x, y: m.screenY - offset.y })
  const move = (m: PointerEvent) => {
    if (!live) {
      if (Math.hypot(m.screenX - sx, m.screenY - sy) < 5) return
      live = true
      offset = ipc.sendSync('dock-drag-start')
      document.body.classList.add('dragging')
      el.classList.add('lifted')
    }
    const at = here(m)
    target = targetAt(at.x, at.y, from, tab)
    ipc.send('dock-drag', { x: at.x, y: at.y, label: tab, rect: target && target.kind !== 'float' ? target.rect : null })
  }
  const stop = () => {
    el.removeEventListener('pointermove', move)
    el.removeEventListener('pointerup', up)
    el.removeEventListener('pointercancel', stop)
    if (!live) return
    document.body.classList.remove('dragging')
    el.classList.remove('lifted')
    ipc.send('dock-drag-end')
  }
  const up = (m: PointerEvent) => {
    stop()
    if (live) { if (target) apply(target, tab, from, { x: m.screenX, y: m.screenY }); return }
    const now = performance.now(), again = lastTap.tab === tab && now - lastTap.at < 350
    lastTap = { tab, at: now }
    if (!again) { from.active = tab; render(); return }
    lastTap = { tab: '', at: 0 }
    if (floats.some((f) => f.pane === from)) { takeTab(from, tab); dockHome(tab); render() } else float(tab, from, { x: m.screenX, y: m.screenY })
  }
  el.addEventListener('pointermove', move)
  el.addEventListener('pointerup', up)
  el.addEventListener('pointercancel', stop)
}

function paneEl(p: Pane, doc: Document) {
  const el = doc.createElement('div')
  el.className = 'pane'
  el.dataset.slot = p.id
  const strip = doc.createElement('div')
  strip.className = 'ph tabstrip'
  strip.setAttribute('role', 'tablist')
  for (const t of p.tabs) {
    const b = doc.createElement('button')
    b.className = 'dtab'
    b.textContent = t
    b.setAttribute('role', 'tab')
    b.setAttribute('aria-selected', String(p.active === t))
    b.addEventListener('pointerdown', (e) => tabDown(e, t, p))
    strip.append(b)
  }
  const body = doc.createElement('div')
  body.className = 'fill col'
  for (const t of p.tabs) {
    const panel = panels.get(t)!
    panel.hidden = t !== p.active
    body.append(panel)
  }
  el.append(strip, body)
  return el
}

function splitter(s: Split, i: number, el: HTMLElement) {
  const a = s.kids[i], b = s.kids[i + 1]
  const named = a.kind === 'pane' ? a : b.kind === 'pane' ? b : null
  const h = document.createElement('div')
  h.className = `split split-${s.dir === 'row' ? 'x' : 'y'}`
  if (named) h.dataset.testid = `split-${named.id}`
  h.addEventListener('pointerdown', (e) => {
    e.preventDefault()
    h.setPointerCapture(e.pointerId)
    const horizontal = s.dir === 'row', kids = Array.from(el.children).filter((c) => c.classList.contains('kid')) as HTMLElement[]
    const px = (k: HTMLElement) => (horizontal ? k.offsetWidth : k.offsetHeight)
    const pa = px(kids[i]), pb = px(kids[i + 1]), ga = s.grow[i], gb = s.grow[i + 1]
    const start = horizontal ? e.clientX : e.clientY
    const move = (m: PointerEvent) => {
      const d = Math.max(MIN - pa, Math.min(pb - MIN, (horizontal ? m.clientX : m.clientY) - start))
      s.grow[i] = (ga + gb) * ((pa + d) / (pa + pb))
      s.grow[i + 1] = ga + gb - s.grow[i]
      kids[i].style.flexGrow = String(s.grow[i])
      kids[i + 1].style.flexGrow = String(s.grow[i + 1])
      moved()
    }
    const up = () => { h.removeEventListener('pointermove', move); h.removeEventListener('pointerup', up) }
    h.addEventListener('pointermove', move)
    h.addEventListener('pointerup', up)
  })
  return h
}

function build(n: Node): HTMLElement {
  if (n.kind === 'split') {
    const el = document.createElement('div')
    el.className = `dsplit d-${n.dir}`
    n.kids.forEach((k, i) => {
      const kid = document.createElement('div')
      kid.className = 'kid'
      kid.style.flexGrow = String(n.grow[i])
      kid.append(build(k))
      if (i) el.append(splitter(n, i - 1, el))
      el.append(kid)
    })
    return el
  }
  const el = n.kind === 'pane' ? paneEl(n, document) : document.createElement('div')
  if (n.kind === 'view') { el.className = 'fill col'; el.append(panels.get('Viewport')!) }
  el.dataset.leaf = n.kind
  leaves.set(el, n)
  return el
}

/** Moving a node resets its scroll, so scroll positions are carried across a rebuild. */
function render() {
  const scrolled = Array.from(panels.values()).flatMap((p) => Array.from(p.querySelectorAll<HTMLElement>('.pb'))).map((el) => ({ el, top: el.scrollTop }))
  host.replaceChildren(build(root))
  for (const f of floats) f.body.replaceChildren(paneEl(f.pane, f.body.ownerDocument))
  for (const s of scrolled) s.el.scrollTop = s.top
  moved()
}

/** Holds the panels, which each exist once and move between panes, so they keep their state. */
export function DockHost({ views }: { views: { name: string; view: () => unknown }[] }) {
  let store: HTMLDivElement | undefined, dock: HTMLDivElement | undefined
  onMount(() => {
    host = dock!
    for (const el of Array.from(store!.children) as HTMLElement[]) panels.set(el.dataset.panel!, el)
    render()
  })
  return (
    <div class="dock">
      <div hidden ref={store}>{views.map((p) => <div key={p.name} class="fill col" data-panel={p.name}>{p.view() as any}</div>)}</div>
      <div class="fill col" ref={dock} />
    </div>
  )
}
