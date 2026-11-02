import { effect, onMount } from 'weft'
import { ipc } from './store'
import { layouts } from './layouts'
import { go, view, views, type View } from './nav'
import { delegateIn } from './delegate'
import { dress } from './dress'

/** Every window is a dock area: a tree of splits and panes of tabs. A tree is plain JSON, so it saves as it stands. */
export type Pane = { kind: 'pane'; id: string; tabs: string[]; active: string }
export type Split = { kind: 'split'; dir: 'row' | 'col'; kids: Node[]; grow: number[] }
export type Node = Pane | Split
type Area = { name: string; root: Node | null; host: HTMLElement; win: Window; title?: HTMLElement; closing?: boolean }
type Side = 'left' | 'right' | 'top' | 'bottom'
type Rect = { x: number; y: number; w: number; h: number }
type Point = { x: number; y: number }
type Target = { rect: Rect } & ({ kind: 'float' } | { kind: 'edge'; area: Area; side: Side } | { kind: 'side'; area: Area; leaf: Pane; side: Side } | { kind: 'tab'; pane: Pane; at: number } | { kind: 'empty'; area: Area })

export const pane = (id: string, tabs: string[]): Pane => ({ kind: 'pane', id, tabs, active: tabs[0] })
const main: Area = { name: '', win: window, host: null as unknown as HTMLElement, root: null }
const saved: Record<string, Node | null> = {} // each view keeps its own layout
let shown = ''
let areas: Area[] = [main]
let nextId = 0
let viewportIn = ''
let closing: Window[] = []
const panels = new Map<string, HTMLElement>()
const heads = new Map<string, HTMLElement>() // what a panel shows on its tab strip
const home = new Map<string, Pane>() // where a floating tab came from
const leaves = new WeakMap<Element, Pane>()
const MIN = 90, EDGE = 24, SIDE = 0.28

/** Other parts listen here, so the dock needn't know about Core or the action table. */
export const dockHooks = { changed: () => {}, float: (_w: Window) => {} }
const moved = () => window.dispatchEvent(new Event('dock-moved'))
const hasPane = (n: Node, p: Pane): boolean => n === p || (n.kind === 'split' && n.kids.some((k) => hasPane(k, p)))
const areaOf = (p: Pane) => areas.find((a) => a.root && hasPane(a.root, p))!
const allTabs = (n: Node): string[] => (n.kind === 'pane' ? n.tabs : n.kids.flatMap(allTabs))

/** Removes a pane and folds any split left with one child. */
function prune(n: Node, p: Pane): Node | null {
  if (n === p) return null
  if (n.kind !== 'split') return n
  const keep = n.kids.map((k, i) => ({ k: prune(k, p), g: n.grow[i] })).filter((e) => e.k)
  if (!keep.length) return null
  if (keep.length === 1) return keep[0].k
  return { ...n, kids: keep.map((e) => e.k!), grow: keep.map((e) => e.g) }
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

function dockBeside(area: Area, leaf: Pane, side: Side, add: Node) {
  const dir = dirOf(side), parent = findParent(area.root!, leaf)
  if (parent?.dir === dir) {
    const i = parent.kids.indexOf(leaf), half = parent.grow[i] / 2
    parent.grow[i] = half
    parent.kids.splice(before(side) ? i : i + 1, 0, add)
    parent.grow.splice(before(side) ? i : i + 1, 0, half)
    return
  }
  area.root = replace(area.root!, leaf, { kind: 'split', dir, kids: before(side) ? [add, leaf] : [leaf, add], grow: [0.5, 0.5] })
}

function dockEdge(area: Area, side: Side, add: Node) {
  const dir = dirOf(side), share = 0.24, root = area.root
  if (!root) { area.root = add; return }
  if (root.kind === 'split' && root.dir === dir) {
    const sum = root.grow.reduce((a, b) => a + b, 0), g = (sum * share) / (1 - share)
    before(side) ? (root.kids.unshift(add), root.grow.unshift(g)) : (root.kids.push(add), root.grow.push(g))
    return
  }
  area.root = { kind: 'split', dir, kids: before(side) ? [add, root] : [root, add], grow: before(side) ? [share, 1 - share] : [1 - share, share] }
}

/** Closes after render, because on Windows closing a window destroys a viewport still parented to it. */
function closeArea(a: Area) {
  a.closing = true
  areas = areas.filter((x) => x !== a)
  closing.push(a.win)
}

/** Takes a tab out of its pane, and clears the pane away if that was its last. */
function takeTab(from: Pane, tab: string) {
  from.tabs = from.tabs.filter((t) => t !== tab)
  if (from.active === tab) from.active = from.tabs[0] ?? ''
  if (from.tabs.length) return
  const a = areaOf(from)
  a.root = prune(a.root!, from)
  if (!a.root && a !== main) closeArea(a)
}

function place(t: Target, add: Node) {
  if (t.kind === 'tab') {
    t.pane.tabs.splice(t.at, 0, ...allTabs(add))
    t.pane.active = allTabs(add)[0]
  } else if (t.kind === 'edge') dockEdge(t.area, t.side, add)
  else if (t.kind === 'side') dockBeside(t.area, t.leaf, t.side, add)
  else if (t.kind === 'empty') t.area.root = add
}

function dropTab(t: Target, tab: string, from: Pane, at: Point) {
  const source = areaOf(from)
  if (t.kind === 'float') {
    if (source !== main && allTabs(source.root!).length === 1) { ipc.send('float-move', { name: source.name, x: at.x - 60, y: at.y - 11 }); return }
    const size = panels.get(tab)!.getBoundingClientRect()
    home.set(tab, from)
    takeTab(from, tab)
    openFloat(pane(`p${++nextId}`, [tab]), at, size)
    return
  }
  const old = from.tabs.indexOf(tab)
  takeTab(from, tab)
  if (t.kind === 'tab' && t.pane === from && old < t.at) t.at--
  place(t, t.kind === 'tab' ? pane('', [tab]) : pane(`p${++nextId}`, [tab]))
  render(true)
}

function dockHome(tab: string) {
  const p = home.get(tab), a = p && (areas.find((x) => x.root && hasPane(x.root, p)) || Object.values(saved).find((n) => n && hasPane(n, p)))
  if (p && a) { p.tabs.push(tab); p.active = tab } else dockEdge(main, 'right', pane(`p${++nextId}`, [tab]))
}

/** Panels glide from where they were to where they landed, and the native picture rides along. */
function settle(from: Map<string, Rect>) {
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) return
  const ms = 170, ease = 'cubic-bezier(.2,.8,.2,1)'
  const runs: Animation[] = []
  for (const a of areas) {
    for (const el of Array.from(a.host.querySelectorAll<HTMLElement>('.pane'))) {
      const was = from.get(a.name + el.dataset.slot), now = box(el)
      if (!was) { runs.push(el.animate([{ opacity: 0 }, { opacity: 1 }], { duration: ms, easing: ease })); continue }
      if (Math.abs(was.x - now.x) + Math.abs(was.y - now.y) + Math.abs(was.w - now.w) + Math.abs(was.h - now.h) < 2) continue
      const go = `translate(${was.x - now.x}px,${was.y - now.y}px) scale(${was.w / now.w},${was.h / now.h})`
      runs.push(el.animate([{ transform: go, transformOrigin: '0 0' }, { transform: 'none', transformOrigin: '0 0' }], { duration: ms, easing: ease }))
    }
    a.host.classList.add('settling')
  }
  let on = true
  const follow = () => { moved(); if (on) requestAnimationFrame(follow) }
  requestAnimationFrame(follow)
  // A hidden window never draws a frame, so this ends on a timer and can't leave a panel out of place.
  setTimeout(() => {
    on = false
    for (const r of runs) r.cancel()
    for (const a of areas) a.host.classList.remove('settling')
    moved()
  }, ms + 20)
}

/** Sends everything in a floating window back to where it came from. */
function dockAllHome(a: Area) {
  const tabs = a.root ? allTabs(a.root) : []
  a.root = null
  for (const t of tabs) dockHome(t)
}

/** Gives a window opened on this page the same look, attributes and shortcuts as the main one. */
export function dressWindow(win: Window) {
  const doc = win.document
  for (const a of Array.from(document.documentElement.attributes)) doc.documentElement.setAttribute(a.name, a.value)
  for (const s of Array.from(document.querySelectorAll<HTMLElement>('link[rel=stylesheet],style'))) {
    const c = s.cloneNode(true) as HTMLLinkElement
    if (c.tagName === 'LINK') c.href = (s as HTMLLinkElement).href
    doc.head.append(c)
  }
  delegateIn(doc)
  dress(doc)
  dockHooks.float(win)
}

/** A real window on this same page, so panels moved into it keep their state and their work. */
function openFloat(add: Node, at: Point, size: { width: number; height: number }) {
  const name = `float${++nextId}`
  const w = Math.max(320, size.width), h = Math.max(240, size.height + 48)
  const win = window.open('about:blank', name, `popup,width=${Math.round(w)},height=${Math.round(h)},left=${Math.round(at.x - 60)},top=${Math.round(at.y - 11)}`)!
  const doc = win.document
  dressWindow(win)
  doc.body.classList.add('floating')
  const title = doc.createElement('div')
  title.className = 'ftitle'
  const label = doc.createElement('span')
  const close = doc.createElement('button')
  close.className = 'fclose'
  close.textContent = '×'
  close.setAttribute('aria-label', 'Dock back')
  title.append(label, close)
  const host = doc.createElement('div')
  host.className = 'fill col'
  doc.body.append(title, host)
  const area: Area = { name, root: add, host, win, title: label }
  areas.push(area)
  close.addEventListener('pointerdown', (e) => e.stopPropagation())
  close.addEventListener('click', () => { dockAllHome(area); closeArea(area); render(true) })
  title.addEventListener('pointerdown', (e) => titleDown(e, area))
  win.addEventListener('resize', moved)
  win.addEventListener('pagehide', () => {
    if (area.closing) return
    areas = areas.filter((x) => x !== area)
    dockAllHome(area)
    render(true)
  })
  render(true)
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
const within = (p: Point, r: Rect) => p.x >= r.x && p.y >= r.y && p.x <= r.x + r.w && p.y <= r.y + r.h

/** What a drop at this point in an area would do. Null means nothing would change. */
function hit(area: Area, p: Point, from: Pane | null): Target | null {
  const b = box(area.host), sole = from?.tabs.length === 1
  const pull: Target = { kind: 'float', rect: { ...p, w: 0, h: 0 } } // dropped on its own panel: pull it out
  if (!area.root) return { kind: 'empty', area, rect: b }
  const strips = Array.from(area.host.querySelectorAll('.tabstrip'))
  const gaps: [number, Side][] = [[p.x - b.x, 'left'], [b.x + b.w - p.x, 'right'], [p.y - b.y, 'top'], [b.y + b.h - p.y, 'bottom']]
  const near = gaps.sort((m, n) => m[0] - n[0])[0]
  if (near[0] < EDGE && !strips.some((t) => within(p, box(t)))) return { kind: 'edge', area, side: near[1], rect: edgeRect(near[1], b) }
  for (const el of Array.from(area.host.querySelectorAll('[data-leaf]'))) {
    const r = box(el)
    if (!within(p, r)) continue
    const leaf = leaves.get(el)!
    const strip = el.querySelector('.tabstrip')!
    if (p.y <= box(strip).y + box(strip).h) {
      const tabs = Array.from(strip.querySelectorAll('.dtab'))
      const at = tabs.findIndex((t) => { const q = box(t); return p.x < q.x + q.w / 2 })
      return leaf === from && sole ? null : { kind: 'tab', pane: leaf, at: at < 0 ? tabs.length : at, rect: r }
    }
    const fx = (p.x - r.x) / r.w, fy = (p.y - r.y) / r.h
    const sides: [number, Side][] = [[fx, 'left'], [1 - fx, 'right'], [fy, 'top'], [1 - fy, 'bottom']]
    const side = sides.sort((m, n) => m[0] - n[0])[0]
    if (leaf === from && (sole || side[0] >= SIDE)) return pull
    if (side[0] < SIDE) return { kind: 'side', area, leaf, side: side[1], rect: sideRect(side[1], r) }
    return { kind: 'tab', pane: leaf, at: leaf.tabs.length, rect: r }
  }
  return null
}

/** Searches the windows front to back. `p` is relative to the main window, `offset` is its place on screen. */
function targetAt(p: Point, offset: Point, from: Pane | null, skip?: Area): Target | null {
  for (const a of [...areas].reverse()) {
    if (a === skip) continue
    const o = a === main ? { x: 0, y: 0 } : { x: a.win.screenX - offset.x, y: a.win.screenY - offset.y }
    const q = { x: p.x - o.x, y: p.y - o.y }
    if (!within(q, box(a.host))) continue
    const t = hit(a, q, from)
    return t && { ...t, rect: { ...t.rect, x: t.rect.x + o.x, y: t.rect.y + o.y } }
  }
  return { kind: 'float', rect: { ...p, w: 0, h: 0 } }
}

function setDragging(on: boolean, cls: string) {
  for (const a of areas) a.host.ownerDocument.body.classList.toggle(cls, on)
}

/** Shared by tabs and floating title bars: a press that turns into a drag past a few pixels. */
function press(e: PointerEvent, cls: string, begin: () => void, drag: (m: PointerEvent, offset: Point, p: Point) => void, end: (m: PointerEvent, live: boolean) => void) {
  const el = e.currentTarget as HTMLElement
  el.setPointerCapture(e.pointerId)
  const sx = e.screenX, sy = e.screenY
  let live = false, offset = { x: 0, y: 0 }
  const here = (m: PointerEvent) => (m.view === window ? { x: m.clientX, y: m.clientY } : { x: m.screenX - offset.x, y: m.screenY - offset.y })
  const move = (m: PointerEvent) => {
    if (!live) {
      if (Math.hypot(m.screenX - sx, m.screenY - sy) < 5) return
      live = true
      offset = ipc.sendSync('dock-drag-start')
      setDragging(true, cls)
      begin()
    }
    drag(m, offset, here(m))
  }
  const stop = () => {
    el.removeEventListener('pointermove', move)
    el.removeEventListener('pointerup', up)
    el.removeEventListener('pointercancel', stop)
    if (!live) return
    setDragging(false, cls)
    ipc.send('dock-drag-end')
  }
  const up = (m: PointerEvent) => { stop(); end(m, live) }
  el.addEventListener('pointermove', move)
  el.addEventListener('pointerup', up)
  el.addEventListener('pointercancel', stop)
}

let lastTap = { tab: '', at: 0 }

function tabDown(e: PointerEvent, tab: string, from: Pane) {
  if (e.button !== 0) return
  e.preventDefault()
  const el = e.currentTarget as HTMLElement
  let target: Target | null = null
  press(e, 'dragging', () => el.classList.add('lifted'), (_m, offset, p) => {
    target = targetAt(p, offset, from)
    const outline = target?.kind === 'float' ? { x: p.x - 60, y: p.y - 11, w: 320, h: 240 } : null
    ipc.send('dock-drag', { x: p.x, y: p.y, label: tab, rect: outline ?? target?.rect ?? null, loose: !!outline })
  }, (m, live) => {
    el.classList.remove('lifted')
    const at = { x: m.screenX, y: m.screenY }
    if (live) { if (target) dropTab(target, tab, from, at); return }
    const now = performance.now(), again = lastTap.tab === tab && now - lastTap.at < 350
    lastTap = again ? { tab: '', at: 0 } : { tab, at: now }
    if (!again) { from.active = tab; render(); return }
    if (areaOf(from) !== main) { takeTab(from, tab); dockHome(tab); render(true) } else dropTab({ kind: 'float', rect: { x: 0, y: 0, w: 0, h: 0 } }, tab, from, at)
  })
}

/** Drags a floating window by its title bar. It moves live, and drops into any dock like a tab does. */
function titleDown(e: PointerEvent, area: Area) {
  if (e.button !== 0) return
  e.preventDefault()
  const dx = e.screenX - area.win.screenX, dy = e.screenY - area.win.screenY
  const label = area.title?.textContent ?? ''
  let target: Target | null = null
  press(e, 'moving', () => {}, (m, offset, p) => {
    ipc.send('float-move', { name: area.name, x: m.screenX - dx, y: m.screenY - dy })
    target = targetAt(p, offset, null, area)
    ipc.send('dock-drag', { x: p.x, y: p.y, label, rect: target && target.kind !== 'float' ? target.rect : null })
  }, (_m, live) => {
    if (live) dockHooks.changed()
    if (!live || !target || target.kind === 'float') return
    const tree = area.root!
    area.root = null
    closeArea(area)
    place(target, tree)
    render(true)
  })
}

/** The pane filling the main window, by id, as Unity's Maximize does; the rest of the layout waits behind it untouched. */
let maxed = ''

function paneEl(p: Pane, doc: Document) {
  const el = doc.createElement('div')
  el.className = p.id === maxed ? 'pane max' : 'pane'
  el.dataset.slot = p.id
  el.dataset.leaf = 'pane'
  leaves.set(el, p)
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
  const head = heads.get(p.active)
  if (head) strip.append(head)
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

function splitter(s: Split, i: number, el: HTMLElement, doc: Document) {
  const a = s.kids[i], b = s.kids[i + 1]
  const named = a.kind === 'pane' ? a : b.kind === 'pane' ? b : null
  const h = doc.createElement('div')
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
    const up = () => { h.removeEventListener('pointermove', move); h.removeEventListener('pointerup', up); dockHooks.changed() }
    h.addEventListener('pointermove', move)
    h.addEventListener('pointerup', up)
  })
  return h
}

function build(n: Node, doc: Document): HTMLElement {
  if (n.kind === 'pane') return paneEl(n, doc)
  const el = doc.createElement('div')
  el.className = `dsplit d-${n.dir}`
  // Shares must add up to the whole, or a panel leaving would leave a blank gap.
  const sum = n.grow.reduce((a, b) => a + b, 0)
  n.grow = n.grow.map((g) => g / sum)
  n.kids.forEach((k, i) => {
    const kid = doc.createElement('div')
    kid.className = 'kid'
    kid.style.flexGrow = String(n.grow[i])
    kid.append(build(k, doc))
    if (i) el.append(splitter(n, i - 1, el, doc))
    el.append(kid)
  })
  return el
}

/** Moving a node resets its scroll, so scroll positions are carried across a rebuild. */
function render(glide = false) {
  const was = new Map<string, Rect>()
  if (glide) for (const a of areas) for (const el of Array.from(a.host.querySelectorAll<HTMLElement>('.pane'))) was.set(a.name + el.dataset.slot, box(el))
  const scrolled = Array.from(panels.values()).flatMap((p) => Array.from(p.querySelectorAll<HTMLElement>('.pb'))).map((el) => ({ el, top: el.scrollTop }))
  const holder = (n: Node | null): boolean => !!n && (n.kind === 'pane' ? n.id === maxed : n.kids.some(holder))
  if (maxed && !holder(main.root)) maxed = ''
  for (const a of areas) {
    const doc = a.host.ownerDocument
    a.host.replaceChildren(...(a.root ? [build(a.root, doc)] : []))
    a.host.classList.toggle('maxed', a === main && !!maxed)
    if (a.title) a.title.textContent = doc.title = a.root ? allTabs(a.root).join(', ') : ''
  }
  for (const s of scrolled) s.el.scrollTop = s.top
  const owner = areas.find((a) => a.root && allTabs(a.root).includes('Viewport'))
  if (owner && owner.name !== viewportIn) { viewportIn = owner.name; ipc.send('vp-host', owner.name) }
  moved()
  if (glide) settle(was)
  const done = closing
  closing = []
  if (done.length) setTimeout(() => done.forEach((w) => w.close()), 60)
  dockHooks.changed()
}

/** Swaps in a view's layout. Panels floated out stay out, wherever they came from. */
function showView(id: string) {
  if (shown) saved[shown] = main.root
  shown = id
  if (!(id in saved)) saved[id] = layouts()[id]
  main.root = saved[id]
  render(true)
}

/** One floating window as saved: its tree, and where it sits on screen. */
export type SavedFloat = { root: Node; x: number; y: number; w: number; h: number }

const copy = <T,>(n: T): T => JSON.parse(JSON.stringify(n))

/** What's saved now: every view's tree and every floating window. Nothing here shares with the live trees. */
export function layoutState() {
  const trees: Record<string, Node | null> = {}
  for (const v of views) trees[v] = copy(v === shown ? main.root : v in saved ? saved[v] : layouts()[v])
  const floats: SavedFloat[] = areas.filter((a) => a !== main && a.root).map((a) => ({ root: copy(a.root!), x: a.win.screenX, y: a.win.screenY, w: a.win.outerWidth, h: a.win.outerHeight }))
  return { trees, floats }
}

/** Saved data can be old or hand-edited, so it's rebuilt panel by panel. Each panel lands once, and unknown ones are dropped. */
function revive(n: any, seen: Set<string>): Node | null {
  if (n?.kind === 'pane') {
    const tabs: string[] = (Array.isArray(n.tabs) ? n.tabs : []).filter((t: string) => panels.has(t) && !seen.has(t) && seen.add(t))
    if (!tabs.length) return null
    const num = /^p(\d+)$/.exec(String(n.id))
    if (num) nextId = Math.max(nextId, Number(num[1]))
    return { kind: 'pane', id: n.id ? String(n.id) : `p${++nextId}`, tabs, active: tabs.includes(n.active) ? n.active : tabs[0] }
  }
  if (n?.kind !== 'split' || !Array.isArray(n.kids)) return null
  const keep = n.kids.map((k: unknown, i: number) => ({ k: revive(k, seen), g: Number(n.grow?.[i]) > 0 ? Number(n.grow[i]) : 1 })).filter((e: { k: Node | null }) => e.k)
  if (!keep.length) return null
  if (keep.length === 1) return keep[0].k
  return { kind: 'split', dir: n.dir === 'col' ? 'col' : 'row', kids: keep.map((e: { k: Node }) => e.k), grow: keep.map((e: { g: number }) => e.g) }
}

/** Replaces every layout. `first` wins any panel two layouts both claim. A panel nothing claims goes back to its own view. */
export function loadLayouts(trees: Record<string, unknown>, floats: SavedFloat[] = [], first = '') {
  for (const a of areas.filter((x) => x !== main)) closeArea(a)
  const seen = new Set<string>(), start = shown || 'scene', fresh = layouts()
  const restored = floats.map((f) => ({ ...f, root: revive(f.root, seen) })).filter((f) => f.root)
  const order = [...new Set([first, start, ...views])].filter((v) => (views as readonly string[]).includes(v))
  for (const v of order) saved[v] = revive(v in trees ? trees[v] : fresh[v], seen)
  for (const name of panels.keys()) {
    if (seen.has(name)) continue
    const v = views.find((id) => fresh[id] && allTabs(fresh[id]).includes(name)) ?? 'scene'
    const lost: Area = { ...main, root: saved[v] }
    dockEdge(lost, 'right', pane(`p${++nextId}`, [name]))
    saved[v] = lost.root
  }
  home.clear()
  main.root = saved[start]
  render(false)
  for (const f of restored) openFloat(f.root!, { x: f.x + 60, y: f.y + 11 }, { width: f.w, height: f.h - 48 })
}

export const resetLayouts = () => loadLayouts({})

/** Opens a saved workspace, which is one view's tree and its floating windows. */
export function applyWorkspace(w: { view: string; root: unknown; floats?: SavedFloat[] }) {
  const { trees } = layoutState()
  loadLayouts({ ...trees, [w.view]: w.root }, w.floats ?? [], w.view)
  go(w.view as View)
}

/** Brings a panel to the front, wherever it lives. One in no layout yet joins `beside`'s pane, as its new tab. */
/** Makes the pane holding that panel fill the main window, or with null puts the layout back. */
export function maximize(name: string | null) {
  const holding = (n: Node | null): Pane | null => !n ? null : n.kind === 'pane' ? (n.tabs.includes(name ?? '') ? n : null) : n.kids.map(holding).find(Boolean) ?? null
  const p = name ? holding(main.root) : null
  if (name && !p) return false
  if (p) p.active = name!
  maxed = p?.id ?? ''
  render()
  return true
}
export const maximized = () => !!maxed

export function revealPanel(name: string, beside?: string) {
  const holding = (tab: string) => (n: Node | null): Pane | null => !n ? null : n.kind === 'pane' ? (n.tabs.includes(tab) ? n : null) : n.kids.map(holding(tab)).find(Boolean) ?? null
  const show = (tab: string) => {
    const find = holding(tab)
    const a = areas.find((x) => find(x.root))
    if (a) return { pane: find(a.root)!, go: () => { render(); a.win.focus() } }
    const v = views.find((id) => id !== shown && find(saved[id] ?? null))
    return v ? { pane: find(saved[v])!, go: () => go(v) } : null
  }
  const at = show(name) ?? (beside ? show(beside) : null)
  if (!at) return
  if (!at.pane.tabs.includes(name)) at.pane.tabs.push(name)
  at.pane.active = name
  at.go()
}

export const openWindows = () => areas.map((a) => a.win)
/** The main window's box for a panel, or null when it isn't showing there. */
export function panelBox(name: string) {
  const el = panels.get(name)
  if (!el || el.ownerDocument !== document || !el.offsetWidth) return null
  return box(el)
}

export type Panel = { name: string; view: () => unknown; head?: () => unknown }

/** Holds the panels, which each exist once and move between panes, so they keep their state. */
export function DockHost({ views }: { views: Panel[] }) {
  let store: HTMLDivElement | undefined, dock: HTMLDivElement | undefined, tops: HTMLDivElement | undefined
  onMount(() => {
    main.host = dock!
    for (const el of Array.from(store!.children) as HTMLElement[]) panels.set(el.dataset.panel!, el)
    for (const el of Array.from(tops!.children) as HTMLElement[]) heads.set(el.dataset.head!, el)
    effect(() => showView(view.value))
  })
  return (
    <div class="dock">
      <div hidden ref={store}>{views.map((p) => <div key={p.name} class="fill col" data-panel={p.name}>{p.view() as any}</div>)}</div>
      <div hidden ref={tops}>{views.filter((p) => p.head).map((p) => <div key={p.name} class="phead" data-head={p.name}>{p.head!() as any}</div>)}</div>
      <div class="fill col" ref={dock} />
    </div>
  )
}
