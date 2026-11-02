// Live play: the Play button, and the dropdown of targets beside it. The main process builds and runs the game. [private]
import { derived, state } from 'weft'
import { render } from 'weft/dom'
import { maximize, revealPanel } from './Dock'
import { popover } from './popover'
import { ipc, status } from './store'

type Target = { id: string; label: string; on: boolean; ready: boolean; why: string; devices: 'ios' | 'android' | null; device: string | null }
type Device = { id: string; label: string; detail: string; kind: string; on: boolean; ready: boolean; why?: string }
type List = { entry: string | null; default: string; playing: string | null; targets: Target[]; error?: string }

export const list = state<List | null>(null)
/** When the build began, and how long the last one took, in seconds. */
const startedAt = state(0), took = state(0), now = state(Date.now())
setInterval(() => { if (startedAt.value) now.value = Date.now() }, 250)
/** What the play session is doing: building, playing, stopped or failed. */
export const play = state<{ id: string; state: string; message?: string; frames?: string | null } | null>(null)

const labelOf = (id: string) => list.value?.targets.find((t) => t.id === id)?.label ?? id
export async function refresh() { list.value = await ipc.invoke('play-targets') }

/** Maximize on Play, as in Unity: the game fills the window while it plays, and the layout comes back when it stops. */
const remembered = () => { try { return localStorage.getItem('keel.game.maxOnPlay') === '1' } catch { return false } }
export const maxOnPlay = state(remembered())
export const big = state(false)
export function setMaxOnPlay(on: boolean) {
  maxOnPlay.value = on
  try { localStorage.setItem('keel.game.maxOnPlay', on ? '1' : '0') } catch {}
}
export function toggleBig(on = !big.value) { big.value = on && maximize('Viewport') ; if (!on) maximize(null) }

ipc.on('play-state', (_e: unknown, m: { id: string; state: string; message?: string; frames?: string | null }) => {
  play.value = m
  if (m.state === 'playing' && m.frames && maxOnPlay.value) toggleBig(true)
  else if ((m.state === 'stopped' || m.state === 'failed') && big.value) toggleBig(false)
  if (m.state !== 'playing') paused.value = false
  if (m.state === 'building') startedAt.value = Date.now()
  else if (startedAt.value) { took.value = (Date.now() - startedAt.value) / 1000; startedAt.value = 0 }
  status.value = m.state === 'failed' ? `Play failed: ${m.message}` : m.state === 'building' ? `Building for ${labelOf(m.id)}` : m.state === 'playing' ? `Playing on ${labelOf(m.id)}` : 'Stopped'
})

ipc.on('play-list', (_e: unknown, l: List) => { list.value = l })

/** Play runs the game inside the editor where the target can, in the Game panel beside the viewport. */
export async function startPlay(id?: string) {
  revealPanel('Viewport')
  const r = await ipc.invoke('play-start', id)
  if (r?.error) status.value = `Can't play: ${r.error}`
  refresh()
}
/** Build makes the target's own build and opens it: the app, the ROM in its emulator, the page. */
export async function startBuild(id?: string) {
  const r = await ipc.invoke('play-start', id, { build: true })
  if (r?.error) status.value = `Can't build: ${r.error}`
  refresh()
}
export const stopPlay = () => ipc.invoke('play-stop')
export const busy = () => play.value?.state === 'building' || play.value?.state === 'playing'
/** Pause and Step work on a game that plays inside the editor. */
export const paused = state(false)
export const canPause = () => play.value?.state === 'playing' && !!play.value.frames
export function togglePause() {
  if (!canPause()) return
  paused.value = !paused.value
  ipc.send('play-input', `p ${paused.value ? 1 : 0}`)
}
export function stepOnce() {
  if (!canPause()) return
  if (!paused.value) togglePause()
  ipc.send('play-input', 'n')
}

const set = async (change: object) => { list.value = await ipc.invoke('play-set', change) }
/** Simulators, emulators and phones on this computer, for the targets that send to one. */
const devices = state<Record<string, Device[]> | null>(null)
const findDevices = async (fresh = false) => { devices.value = await ipc.invoke('play-devices', fresh) }

/** Which device a phone target goes to. Automatic is one already running, else the first that can. */
function DevicePick({ t }: { t: Target }) {
  const all = () => devices.value?.[t.devices!] ?? []
  const group = (name: string, ds: Device[]) => ds.length > 0 && (
    <optgroup label={name}>{ds.map((d) => <option key={d.id} value={d.id} disabled={!d.ready} title={d.why ?? ''}>{d.label} · {d.detail}{!d.ready && d.why ? ` (${d.why})` : ''}</option>)}</optgroup>
  )
  return (
    <div class="pm-dev" data-target={t.id}>
      <span class="dim3">On</span>
      <select aria-label={`Device for ${t.label}`} data-testid={`device-${t.id}`} value={t.device ?? ''} onChange={(e: Event) => set({ id: t.id, device: (e.currentTarget as HTMLSelectElement).value || null })}>
        <option value="">{devices.value ? 'Automatic' : 'Looking…'}</option>
        {group('On now', all().filter((d) => d.on && d.kind !== 'phone'))}
        {group('Phones', all().filter((d) => d.kind === 'phone'))}
        {group(t.devices === 'ios' ? 'Simulators' : 'Emulators', all().filter((d) => !d.on && d.kind !== 'phone'))}
      </select>
      <button title="Look again" data-testid={`device-refresh-${t.id}`} onClick={() => findDevices(true)}>↻</button>
    </div>
  )
}
const shown = derived(() => list.value?.targets ?? [])

function Targets({ close }: { close: () => void }) {
  const on = derived(() => shown.value.filter((t) => t.on))
  const off = derived(() => shown.value.filter((t) => !t.on))
  return (
    <div class="pm" data-testid="play-targets">
      {list.value?.error && <div class="pm-empty">{list.value.error}</div>}
      <label class="pm-opt"><input type="checkbox" data-testid="max-on-play" checked={maxOnPlay.value} onChange={(e: Event) => setMaxOnPlay((e.currentTarget as HTMLInputElement).checked)} />Maximize on Play<span class="dim3">the game fills the window while it plays</span></label>
      <div class="pm-head">Play on</div>
      {on.value.length === 0 && <div class="pm-empty">No targets on. Turn one on below.</div>}
      {on.value.map((t) => (
        <>
        <div key={t.id} class="pm-row" data-target={t.id} aria-disabled={!t.ready}>
          <button class="pm-go" disabled={!t.ready} title={t.ready ? `Play on ${t.label}` : t.why} onClick={() => { close(); startPlay(t.id) }}>{t.label}</button>
          <button class={`pm-def${t.id === list.value?.default ? ' is' : ''}`} title="Use for the Play button" onClick={() => set({ id: t.id, default: true })}>{t.id === list.value?.default ? 'Default' : 'Make default'}</button>
          <button class="pm-off" title="Turn off" onClick={() => set({ id: t.id, on: false })}>×</button>
        </div>
        {t.devices && t.ready && <DevicePick t={t} />}
        </>
      ))}
      <div class="pm-head">Turn on</div>
      <div class="pm-more">
        {off.value.map((t) => (
          <button key={t.id} class="pm-add" data-target={t.id} disabled={!t.ready} title={t.ready ? `Turn on ${t.label}` : t.why} onClick={() => set({ id: t.id, on: true })}>
            {t.label}{!t.ready && <span class="dim3"> · {t.why}</span>}
          </button>
        ))}
      </div>
    </div>
  )
}

export async function openTargets(e: MouseEvent) {
  const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
  await refresh()
  if (list.value?.targets.some((t) => t.on && t.devices)) findDevices()
  popover(300, 420, Math.round(r.bottom + 4), (host, close) => render(() => <Targets close={close} />, host), Math.max(8, Math.round(r.right - 300)))
}

const shownId = derived(() => (busy() ? play.value!.id : list.value?.default) || '')

export function PlayControls() {
  return (
    <>
      <div class="tg"><span class="dim">Target</span><button class="btn ghost" data-testid="play-target" onClick={openTargets}>{shownId.value ? labelOf(shownId.value) : 'None'} ▾</button></div>
      <div class="tg play-group" role="group" aria-label="Play">
        <button class={`play-btn${busy() ? ' on' : ''}`} data-testid="play" title={busy() ? 'Stop (Cmd+P)' : `Play ${shownId.value ? labelOf(shownId.value) : 'the default target'} inside the editor (Cmd+P)`} aria-pressed={busy()} onClick={() => (busy() ? stopPlay() : startPlay())}>{play.value?.state === 'building' ? <i class="spin" /> : busy() ? '■' : '▶'}</button>
        <button class={`play-btn${paused.value ? ' on' : ''}`} data-testid="pause" title="Pause (Cmd+Shift+P)" aria-pressed={paused.value} disabled={!canPause()} onClick={togglePause}>❚❚</button>
        <button class="play-btn" data-testid="step" title="Step one tick (Cmd+Alt+P)" disabled={!canPause()} onClick={stepOnce}>▶❚</button>
        <span class="play-note" data-testid="play-note">{play.value?.state === 'building' ? `Building ${labelOf(play.value.id)} · ${Math.max(0, (now.value - startedAt.value) / 1000).toFixed(0)} s` : paused.value ? 'Paused' : play.value?.state === 'playing' && took.value ? `Built in ${took.value.toFixed(1)} s` : ''}</span>
      </div>
      <div class="tg"><button class="btn ghost" data-testid="build" disabled={busy()} title={`Build for ${shownId.value ? labelOf(shownId.value) : 'the default target'} and open it`} onClick={() => startBuild()}>Build</button></div>
    </>
  )
}
