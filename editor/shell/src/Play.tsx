// Live play: the Play button, and the dropdown of targets beside it. The main process builds and runs the game. [private]
import { derived, state } from 'weft'
import { render } from 'weft/dom'
import { revealPanel } from './Dock'
import { popover } from './popover'
import { ipc, status } from './store'

type Target = { id: string; label: string; on: boolean; ready: boolean; why: string }
type List = { entry: string | null; default: string; playing: string | null; targets: Target[]; error?: string }

export const list = state<List | null>(null)
/** What the play session is doing: building, playing, stopped or failed. */
export const play = state<{ id: string; state: string; message?: string; frames?: string | null } | null>(null)

const labelOf = (id: string) => list.value?.targets.find((t) => t.id === id)?.label ?? id
export async function refresh() { list.value = await ipc.invoke('play-targets') }

ipc.on('play-state', (_e: unknown, m: { id: string; state: string; message?: string; frames?: string | null }) => {
  play.value = m
  status.value = m.state === 'failed' ? `Play failed: ${m.message}` : m.state === 'building' ? `Building for ${labelOf(m.id)}` : m.state === 'playing' ? `Playing on ${labelOf(m.id)}` : 'Stopped'
})

ipc.on('play-list', (_e: unknown, l: List) => { list.value = l })

/** Play runs the game inside the editor where the target can, in the Game panel beside the viewport. */
export async function startPlay(id?: string) {
  revealPanel('Game', 'Viewport')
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

const set = async (change: object) => { list.value = await ipc.invoke('play-set', change) }
const shown = derived(() => list.value?.targets ?? [])

function Targets({ close }: { close: () => void }) {
  const on = derived(() => shown.value.filter((t) => t.on))
  const off = derived(() => shown.value.filter((t) => !t.on))
  return (
    <div class="pt" data-testid="play-targets">
      {list.value?.error && <div class="pt-empty">{list.value.error}</div>}
      <div class="pt-head">Play on</div>
      {on.value.length === 0 && <div class="pt-empty">No targets on. Turn one on below.</div>}
      {on.value.map((t) => (
        <div key={t.id} class="pt-row" data-target={t.id} aria-disabled={!t.ready}>
          <button class="pt-go" disabled={!t.ready} title={t.ready ? `Play on ${t.label}` : t.why} onClick={() => { close(); startPlay(t.id) }}>{t.label}</button>
          <button class={`pt-def${t.id === list.value?.default ? ' is' : ''}`} title="Use for the Play button" onClick={() => set({ id: t.id, default: true })}>{t.id === list.value?.default ? 'Default' : 'Make default'}</button>
          <button class="pt-off" title="Turn off" onClick={() => set({ id: t.id, on: false })}>×</button>
        </div>
      ))}
      <div class="pt-head">Turn on</div>
      <div class="pt-more">
        {off.value.map((t) => (
          <button key={t.id} class="pt-add" data-target={t.id} disabled={!t.ready} title={t.ready ? `Turn on ${t.label}` : t.why} onClick={() => set({ id: t.id, on: true })}>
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
  popover(300, 420, Math.round(r.bottom + 4), (host, close) => render(() => <Targets close={close} />, host), Math.max(8, Math.round(r.right - 300)))
}

const shownId = derived(() => (busy() ? play.value!.id : list.value?.default) || '')

export function PlayControls() {
  return (
    <>
      <div class="tg"><span class="dim">Target</span><button class="btn ghost" data-testid="play-target" onClick={openTargets}>{shownId.value ? labelOf(shownId.value) : 'None'} ▾</button></div>
      <div class="tg">
        {busy()
          ? <button class="btn pri" data-testid="play" onClick={stopPlay}>■ {play.value?.state === 'building' ? 'Building' : 'Stop'}</button>
          : <><button class="btn pri" data-testid="play" title={`Play ${shownId.value ? labelOf(shownId.value) : 'the default target'} inside the editor`} onClick={() => startPlay()}>▶ Play</button><button class="btn ghost" data-testid="build" title={`Build for ${shownId.value ? labelOf(shownId.value) : 'the default target'} and open it`} onClick={() => startBuild()}>Build</button></>}
      </div>
    </>
  )
}
