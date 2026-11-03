// The Scene view's shared state. Objects come from Core; the agent loop is still a sample, and it never touches Core. [private]
import { derived, state } from 'weft'
import { nodeRequire } from '../../store'
import { objects } from '../../core'
import { view } from '../../nav'
import { samples } from '../../samples'

export type Frame = 'fight' | 'station' | 'dock'
export type Item = { id: number; time: string; title: string; sub?: string }

/** The tree's rows, from the scene. The first run opens on the ship. */
export const rows = derived(() => Object.keys(objects.value))
export const situations: { t: string; u: string; img: string; p: number }[] = [
  { t: 'Fight over Earth', u: 'Starts 00:00', img: 'native-fight.jpg', p: 0.2 },
  { t: 'Approach the station', u: 'Starts 02:32', img: 'native-station.jpg', p: 0.58 },
  { t: 'Docked, buying fuel', u: 'Starts 04:12', img: 'native-dock.jpg', p: 0.86 },
]

export const live = state(nodeRequire('node:process').env.KEEL_E0_LIVE !== '0')
/** The bar above the native picture in Live, so the HUD stays reachable. */
export const STRIP = 38
/** The Viewport's box while it's mounted, so a drag from a panel can find the picture. */
export const viewportBox: { el?: HTMLElement } = {}
/** A point in the window as fractions of the live picture, or null off it (or with no live picture to drop on). */
export function pictureAt(x: number, y: number): { x: number; y: number } | null {
  const el = viewportBox.el
  if (!live.value || !el || !el.isConnected) return null
  const r = el.getBoundingClientRect(), top = r.top + STRIP, h = r.height - STRIP
  if (r.width < 2 || h < 2 || x < r.left || x > r.right || y < top || y > r.bottom) return null
  return { x: (x - r.left) / r.width, y: (y - top) / h }
}
/** The last click on the picture: what's there, by its real path. */
export const lastPick = state<{ hit: boolean; id: string; part: number; path: string; ms: number } | null>(null)
export const hudMode = state<'Lit' | 'Wire' | 'Heat' | 'Parts'>('Lit')
const chosen = state(samples ? 'ship' : '')
/** The picked object's id. One that's gone, or a project with no ship, falls back to the first object. */
export const picked = {
  get value() { return objects.get(chosen.value) ? chosen.value : rows.value[0] ?? '' },
  set value(id: string) { chosen.value = id },
}
export const pickedObject = derived(() => objects.get(picked.value))
export const pickedName = derived(() => String(pickedObject.value?.name ?? picked.value))
export const p = state(0.2)
export const frame = derived<Frame>(() => (p.value < 0.44 ? 'fight' : p.value < 0.726 ? 'station' : 'dock'))
export const timecode = derived(() => {
  const s = p.value * 347, m = (s / 60) | 0
  return `0${m}:${(s % 60).toFixed(2).padStart(5, '0')}`
})
export function scrub(v: number) { p.value = Math.max(0, Math.min(1, v)) }

export const heat = derived(() => Number(objects.get('ship')?.engine_heat ?? 0.5))
export const paused = state(false)
export const feed = state<Item[]>([])
export const waiting = state<number | null>(null)
export const marks = state<number[]>([])
export const c1 = state({ x: 0.5, y: 0.5 })
export const c2 = state({ x: 18, y: 20 })

/** Elements the loop sweeps; the panels hand them over. */
export const nodes: { feed?: HTMLElement } = {}
export function sweep(e?: Element | null) {
  if (!e) return
  e.classList.remove('swp'); void (e as HTMLElement).offsetWidth; e.classList.add('swp')
  setTimeout(() => e.classList.remove('swp'), 2000)
}

let clock = 9
let ids = 0
export function log(title: string, sub?: string, wait?: boolean) {
  const n = clock++
  const it: Item = { id: ++ids, time: `03:${String(n % 60).padStart(2, '0')}`, title, sub }
  feed.value = [...feed.value, it]
  if (wait) waiting.value = it.id
  marks.value = [...marks.value, (clock * 4.3) % 96]
  requestAnimationFrame(() => { const f = nodes.feed; if (f) { f.scrollTop = 1e5; sweep(f.lastElementChild) } })
}
let si = 0
let hold = false
const script: [number, number, () => void][] = [
  [0.5, 0.66, () => log('Sample: reading ship_art', 'A stand-in session. Nothing here edits the project.')],
  [0.435, 0.655, () => log('Sample: would raise engine heat', 'Agents join Core in a later sprint.')],
  [0.565, 0.655, () => log('Sample: would replay the fight')],
  [0.66, 0.3, () => log('Sample: would check the small targets')],
  [0.5, 0.6, () => log('Sample: keep this?', 'Press Keep or Undo. Neither changes the project.', true)],
]
function reset() { hold = false; feed.value = []; waiting.value = null }
function tick() {
  if (paused.value || hold || view.value !== 'scene') return
  const [x, y, f] = script[si]
  c1.value = { x, y }
  setTimeout(f, 700)
  si++
  if (si >= script.length) { si = 0; hold = true; setTimeout(() => { if (hold) reset() }, 9000) }
}
export function decide(keep: boolean) {
  waiting.value = null
  log(keep ? 'Sample: kept' : 'Sample: undone')
  setTimeout(reset, 3500)
}
export function say(t: string) { if (t) log(`You: ${t}`, 'Sample: not sent anywhere') }

/** The timers behind the sample session. Call once from a mounted panel; `every` is weft's interval. */
export function runLoop(every: (ms: number, fn: () => void) => unknown) {
  setTimeout(() => { c1.value = { x: 0.5, y: 0.5 } }, 100)
  every(2300, tick)
  setTimeout(tick, 500)
  every(3000, () => { c2.value = { x: 10 + Math.random() * 30, y: 12 + Math.random() * 30 } })
}
