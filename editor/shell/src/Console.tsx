// The Console: what a build said and what the running game prints, as in Unity's. It opens by itself when a build fails. [private]
import { derived, effect, onMount, state } from 'weft'
import { on } from 'weft/browser'
import { revealPanel } from './Dock'
import { ipc } from './store'

type Line = { t: number; from: string; kind: 'info' | 'build' | 'game' | 'warn' | 'error' | 'hint'; text: string; code?: string; at?: string }
const most = 2000
const lines = state<Line[]>([])
const kinds = [['all', 'All'], ['error', 'Errors'], ['warn', 'Warnings'], ['game', 'Game'], ['build', 'Build']] as const
const remember = (k: string, fallback: string) => { try { return localStorage.getItem(k) ?? fallback } catch { return fallback } }
const keep = (k: string, v: string) => { try { localStorage.setItem(k, v) } catch {} }
const showing = state(remember('keel.console.show', 'all'))
const clearOnPlay = state(remember('keel.console.clear', '1') === '1')
const errors = derived(() => lines.value.filter((l) => l.kind === 'error').length)
const warnings = derived(() => lines.value.filter((l) => l.kind === 'warn').length)
const shown = derived(() => {
  const k = showing.value
  if (k === 'all') return lines.value
  if (k === 'build') return lines.value.filter((l) => l.kind !== 'game' && l.kind !== 'warn')
  if (k === 'error') return lines.value.filter((l) => l.kind === 'error' || l.kind === 'hint')
  return lines.value.filter((l) => l.kind === k)
})

export const clearConsole = () => { lines.value = [] }

ipc.on('play-log', (_e: unknown, l: Line) => {
  // A new build starts a fresh page when Clear on Play is on.
  const fresh = clearOnPlay.value && l.kind === 'info' && /^Building/.test(l.text)
  const next = fresh ? [l] : [...lines.value, l]
  lines.value = next.length > most ? next.slice(next.length - most) : next
  if (l.kind === 'error') revealPanel('Console', 'Replay')
})

const clock = (t: number) => new Date(t).toTimeString().slice(0, 8)
const mark: Record<Line['kind'], string> = { info: '·', build: '›', game: ' ', warn: '!', error: '✕', hint: '→' }

export function Console() {
  let list: HTMLDivElement | undefined
  onMount(() => {
    // Follow new lines while the list is at the bottom; leave it be once scrolled up to read.
    let atEnd = true
    const watch = () => { atEnd = list!.scrollHeight - list!.scrollTop - list!.clientHeight < 24 }
    on(list!, 'scroll', watch)
    effect(() => { shown.value; queueMicrotask(() => { if (atEnd && list) list.scrollTop = list.scrollHeight }) })
  })
  return (
    <div class="console" data-testid="console">
      <div class="console-bar">
        <button data-testid="console-clear" onClick={clearConsole}>Clear</button>
        <label class="console-opt"><input type="checkbox" checked={clearOnPlay.value} onChange={(e: Event) => { clearOnPlay.value = (e.currentTarget as HTMLInputElement).checked; keep('keel.console.clear', clearOnPlay.value ? '1' : '0') }} />Clear on Play</label>
        <span class="sp" />
        {kinds.map(([k, n]) => (
          <button key={k} class="console-kind" aria-pressed={showing.value === k ? 'true' : 'false'} data-kind={k} onClick={() => { showing.value = k; keep('keel.console.show', k) }}>{n}</button>
        ))}
        <button title="Copy what's shown" onClick={() => navigator.clipboard.writeText(shown.value.map((l) => `${clock(l.t)} ${l.at ? `${l.at} ` : ''}${l.text}`).join('\n'))}>Copy</button>
      </div>
      <div class="console-list mono" ref={list} data-testid="console-list">
        {shown.value.length === 0 && <div class="console-empty dim3">Build output and what the game prints show up here</div>}
        {shown.value.map((l, i) => (
          <div key={i} class={`con-line con-${l.kind}`} data-kind={l.kind}>
            <span class="con-t">{clock(l.t)}</span>
            <span class="con-m">{mark[l.kind]}</span>
            <span class="con-x">{l.at && <b>{l.at} </b>}{l.code && <i>{l.code} </i>}{l.text}</span>
          </div>
        ))}
      </div>
    </div>
  )
}

export function ConsoleHead() {
  return (
    <>
      {errors.value > 0 && <span class="mono c-bad" data-testid="console-errors">✕ {errors.value}</span>}
      {warnings.value > 0 && <span class="mono c-am">! {warnings.value}</span>}
    </>
  )
}
