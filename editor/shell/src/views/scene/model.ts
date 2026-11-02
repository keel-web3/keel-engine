// The Scene view's shared state and the sample agent loop, as in the mockup. Panels read it; none own it. [private]
import { derived, state } from 'weft'
import { nodeRequire } from '../../store'
import { view } from '../../nav'

export type Frame = 'fight' | 'station' | 'dock'
export type Item = { id: number; time: string; title: string; sub?: string }

export const treeRows = [
  { t: 'Player ship', g: 'ship', n: '', d: 'var(--ac)' },
  { t: 'Pirates', g: 'grp', n: '3', d: '' },
  { t: 'Station', g: 'ball', n: '', d: '' },
  { t: 'Earth', g: 'ball', n: 'recipe', d: '' },
  { t: 'Bolts', g: 'grp', n: '112', d: '' },
  { t: 'Stars', g: 'grp', n: 'recipe', d: '' },
  { t: 'Flight HUD', g: 'scr', n: '', d: '' },
  { t: 'Market', g: 'scr', n: '', d: '' },
]
export const situations: { t: string; u: string; img: string; p: number }[] = [
  { t: 'Fight over Earth', u: 'Starts 00:00', img: 'native-fight.jpg', p: 0.2 },
  { t: 'Approach the station', u: 'Starts 02:32', img: 'native-station.jpg', p: 0.58 },
  { t: 'Docked, buying fuel', u: 'Starts 04:12', img: 'native-dock.jpg', p: 0.86 },
]

export const live = state(nodeRequire('node:process').env.KEEL_E0_LIVE === '1')
export const hudMode = state<'Lit' | 'Wire' | 'Heat' | 'Parts'>('Lit')
export const picked = state(0)
export const p = state(0.2)
export const frame = derived<Frame>(() => (p.value < 0.44 ? 'fight' : p.value < 0.726 ? 'station' : 'dock'))
export const timecode = derived(() => {
  const s = p.value * 347, m = (s / 60) | 0
  return `0${m}:${(s % 60).toFixed(2).padStart(5, '0')}`
})
export function scrub(v: number) { p.value = Math.max(0, Math.min(1, v)) }

export const heat = state(0.6)
export const heatBy = state(false)
export const speed = state(50)
export const paused = state(false)
export const feed = state<Item[]>([])
export const waiting = state<number | null>(null)
export const marks = state<number[]>([])
export const c1 = state({ x: 0.5, y: 0.5 })
export const c2 = state({ x: 18, y: 20 })

/** Elements the loop sweeps; the panels hand them over. */
export const nodes: { heat?: HTMLElement; feed?: HTMLElement } = {}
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
export function setHeat(v: number, by: boolean) {
  heat.value = v
  heatBy.value = by
  if (by) sweep(nodes.heat)
}

let si = 0
let hold = false
const script: [number, number, () => void][] = [
  [0.5, 0.66, () => log('Reading ship_art', 'Found the engine pods and the heat value')],
  [0.435, 0.655, () => { setHeat(0.75, true); log('Engine heat 0.60 → 0.75', 'Hot patch, 42 ms. No restart.') }],
  [0.565, 0.655, () => { setHeat(0.9, true); log('Engine heat 0.75 → 0.90') }],
  [0.5, 0.76, () => log('Replayed Fight over Earth', 'Heat stays under its limit')],
  [0.66, 0.3, () => log('Checked the small targets', 'NES and Game Boy ignore this value')],
  [0.5, 0.6, () => log('Done. Keep this?', 'Press Keep, Undo, or tell it what to change', true)],
]
function reset() { hold = false; setHeat(0.6, false); feed.value = []; waiting.value = null }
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
  log(keep ? 'You kept it' : 'You undid it', keep ? 'Saved in checkpoint 42' : 'Back to 0.60')
  if (!keep) setHeat(0.6, false)
  setTimeout(reset, 3500)
}
export function say(t: string) { if (t) log(`You: ${t}`, 'Sent to Art agent') }

let liv = 0
/** The timers behind the sample session. Call once from a mounted panel; `every` is weft's interval. */
export function runLoop(every: (ms: number, fn: () => void) => unknown) {
  setTimeout(() => { c1.value = { x: 0.5, y: 0.5 } }, 100)
  every(2300, tick)
  setTimeout(tick, 500)
  every(3000, () => { c2.value = { x: 10 + Math.random() * 30, y: 12 + Math.random() * 30 } })
  every(500, () => { liv = (liv + 1) % 20; speed.value = 50 + Math.round(Math.sin(liv / 3) * 6) })
}
