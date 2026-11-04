// The tape of a game playing inside the editor: every tick played, kept so you can go back to any of them. [private]
// Drag along it to scrub; the game jumps there and pauses. Playing on from an earlier tick cuts the rest and records anew.
import { state } from 'weft'
import { paused, play, smokeRun, togglePause } from './Play'
import { ipc, status } from './store'

/** The tick on show and how many the tape holds, from the game's own frame header. */
export const tape = state({ at: 0, length: 0 })
export const onTape = () => play.value?.state === 'playing' && !!play.value.frames
const tps = 60
export const clock = (tick: number) => {
  const s = tick / tps
  return `${Math.floor(s / 60)}:${(s % 60).toFixed(1).padStart(4, '0')}`
}
const send = (line: string) => ipc.send('play-input', line)
const hold = () => { if (!paused.value) togglePause() }
/** Pauses, then shows the game at that tick. */
export function goTo(tick: number) {
  hold()
  const to = Math.max(0, Math.min(tape.value.length, Math.round(tick)))
  tape.value = { ...tape.value, at: to }
  send(`g ${to}`)
}

/** The project's saved tapes, newest first. */
const saved = state<{ name: string }[]>([])
/** Moments kept on them: a tape and a tick, to come back to in one pick. */
const kept = state<{ name: string }[]>([])
const listTapes = async () => { saved.value = await ipc.invoke('play-tapes'); kept.value = await ipc.invoke('play-moments') }
async function keepMoment() {
  hold()
  const r = await ipc.invoke('play-moment-keep')
  status.value = r.error ? `Can't keep this moment: ${r.error}` : `Kept ${r.name}`
  listTapes()
}
async function openMoment(name: string) {
  hold()
  const r = await ipc.invoke('play-moment-open', name)
  status.value = r.error ? `Can't open the moment: ${r.error}` : `Opened ${name}`
}
async function saveTape() {
  const r = await ipc.invoke('play-tape-save')
  status.value = r.error ? `Can't save the tape: ${r.error}` : `Saved the tape as ${r.name}`
  setTimeout(listTapes, 300)
}
/** Opens a saved tape: the game starts afresh at its first tick, paused, ready to scrub or play on. */
async function openTape(name: string) {
  if (!name) return
  hold()
  const r = await ipc.invoke('play-tape-open', name)
  status.value = r.error ? `Can't open the tape: ${r.error}` : `Opened ${name}`
}

export function GameTape() {
  let dragging = false
  const at = (e: PointerEvent) => {
    const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
    goTo(((e.clientX - r.left) / r.width) * tape.value.length)
  }
  const t = () => tape.value
  const frac = () => (t().length ? t().at / t().length : 1)
  return (
    <div class="tape" data-testid="game-tape">
      <div class="tape-bar">
        <button title="Back to the start" data-testid="tape-start" onClick={() => goTo(0)}>⏮</button>
        <button title="One tick back" data-testid="tape-back" onClick={() => goTo(t().at - 1)}>◀❚</button>
        <button title="One tick on" data-testid="tape-on" onClick={() => { hold(); send('n') }}>❚▶</button>
        <button title="To the newest tick" data-testid="tape-end" onClick={() => goTo(t().length)}>⏭</button>
        <span class="mono" data-testid="tape-time">{clock(t().at)} <span class="dim3">/ {clock(t().length)}</span></span>
        <span class="mono dim3">tick {t().at}</span>
        <span class="sp" />
        {paused.value && t().at < t().length && <span class="dim3" data-testid="tape-cut">Playing on from here records over the rest</span>}
        {!paused.value && <span class="tape-rec" data-testid="tape-rec">● Recording</span>}
        {smokeRun() && <span class="tape-smoke" data-testid="tape-smoke" title="This game isn't deterministic here: its rules may read the clock and randomness, so a replay of it checks it runs, not that it's the same">Smoke run, not a proof</span>}
        <button class="tape-word" title="Save this tape with the project" data-testid="tape-save" disabled={!t().length} onClick={saveTape}>Save</button>
        <button class="tape-word" title="Save the tape and this tick on it, to come back to this moment" data-testid="tape-keep" disabled={!t().length} onClick={keepMoment}>Keep moment</button>
        <select class="tape-open" aria-label="Open a saved tape" data-testid="tape-open" value="" onFocus={listTapes} onPointerDown={listTapes} onChange={(e: Event) => { const el = e.currentTarget as HTMLSelectElement; if (el.value.startsWith('moment:')) openMoment(el.value.slice(7)); else openTape(el.value); el.value = '' }}>
          <option value="">Open…</option>
          {kept.value.length > 0 && <optgroup label="Moments">{kept.value.map((x) => <option key={x.name} value={`moment:${x.name}`}>{x.name}</option>)}</optgroup>}
          <optgroup label="Tapes">{saved.value.map((x) => <option key={x.name} value={x.name}>{x.name}</option>)}</optgroup>
        </select>
      </div>
      <div
        class="tape-track"
        data-testid="tape-track"
        onPointerDown={(e: PointerEvent) => { dragging = true; (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId); at(e) }}
        onPointerMove={(e: PointerEvent) => { if (dragging) at(e) }}
        onPointerUp={() => { dragging = false }}
        onPointerCancel={() => { dragging = false }}
      >
        <span class="tape-fill" />
        <i class="ph-line" style={`left:${frac() * 100}%`}></i>
      </div>
    </div>
  )
}

export function TapeHead() {
  return <span class="mono dim">{clock(tape.value.at)}</span>
}
