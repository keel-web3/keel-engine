// The support grid: each piece of the game against each machine it's built for, from `molten support`. A cell says
// whether the piece runs as written, as a section's own version, as a `need` part, or is dropped there, and opens the
// line that decides it. Machines that come out the same are one column until you split them. [private]
import { derived, onMount, state } from 'weft'
import { ipc } from '../../store'
import { showSource } from './live'

type Outcome = 'exact' | 'hybrid' | 'custom' | 'dropped' | 'failed'
type Cell = { outcome: Outcome; weight: number; why: string; file?: string; line?: number; section?: string }
type Row = { path: string; what: string; file: string; line: number; weight: number; level: string; need: boolean; from: string; cells: Record<string, Cell> }
type Pipeline = { id: string; label: string; class: string; group?: { name: string; label: string; from: string }; weight: { word: string; from: string; why: string }; counts: Record<Outcome, number>; problems: unknown[] }
type Support = { entry: string; levels: { word: string; weight: number }[]; pipelines: Pipeline[]; rows: Row[]; failed?: unknown[] }

const grid = state<Support | { error: string } | null>(null)
const split = state(false)
const differ = state(true)
const shown = state<{ row: Row; ids: string[] } | null>(null)

let asked = 0
/** The newest answer wins: a game opened meanwhile makes an older one moot. */
async function load() {
  const mine = ++asked
  grid.value = null
  const r = await ipc.invoke('game-support')
  if (mine === asked) grid.value = r
}
ipc.on('play-list', () => { if (asked) load() })

const words: Record<Outcome, string> = { exact: 'As written', hybrid: 'Its own version', custom: 'Custom part', dropped: 'Dropped', failed: 'Can\'t be done' }
const marks: Record<Outcome, string> = { exact: '●', hybrid: '◐', custom: '◆', dropped: '○', failed: '✕' }
/** A piece's short name: a draw or show line by what it draws, `Ship · draw mesh`, the whole line on hover. */
const short = (path: string) => path.replace(/^([\w.]+): (\w+) (\w+).*$/, '$1 · $2 $3')
const same = (a: Cell | undefined, b: Cell | undefined) => a?.outcome === b?.outcome && a?.file === b?.file && a?.line === b?.line

/** The columns: one per machine, or one per group Molten names (a class that takes the same sections), whose cells match. */
const columns = derived(() => {
  const g = grid.value
  if (!g || 'error' in g) return []
  if (split.value) return g.pipelines.map((p) => ({ ids: [p.id], head: p }))
  const out: { ids: string[]; head: Pipeline }[] = []
  for (const p of g.pipelines) {
    const into = out.find((c) => !!p.group && c.head.group?.name === p.group.name && g.rows.every((r) => same(r.cells[c.ids[0]], r.cells[p.id])))
    if (into) into.ids.push(p.id)
    else out.push({ ids: [p.id], head: p })
  }
  return out
})
const rows = derived(() => {
  const g = grid.value
  if (!g || 'error' in g) return []
  return differ.value ? g.rows.filter((r) => Object.values(r.cells).some((c) => c.outcome !== 'exact')) : g.rows
})

export function Support() {
  onMount(() => { load() })
  const g = () => grid.value
  const label = (ids: string[]) => {
    const ps = (g() as Support).pipelines.filter((p) => ids.includes(p.id))
    return ps.length === 1 ? ps[0].label : `${ps[0].group?.label ?? ps[0].label} · ${ps.length}`
  }
  const sum = (ids: string[]) => {
    const p = (g() as Support).pipelines.find((x) => x.id === ids[0])!
    return (['exact', 'hybrid', 'custom', 'dropped', 'failed'] as Outcome[]).filter((o) => p.counts[o]).map((o) => `${p.counts[o]} ${marks[o]}`).join(' ')
  }
  return (
    <div class="pb sg-pb" data-testid="support">
      {!g() ? <p class="dim3 pl-note">Reading the game…</p> : 'error' in g()! ? <p class="ma-ask pl-note" data-testid="support-error">{(g() as { error: string }).error}</p> : (
        <>
          <div class="sg-bar">
            <span class="sg-key">{(Object.keys(words) as Outcome[]).map((o) => <span key={o} class={`sg-o ${o}`}>{marks[o]} {words[o]}</span>)}</span>
            <span class="sp" />
            <label class="cmp-only"><input type="checkbox" data-testid="support-differ" checked={differ.value} onChange={(e: Event) => { differ.value = (e.currentTarget as HTMLInputElement).checked }} />Only what changes</label>
            <label class="cmp-only"><input type="checkbox" data-testid="support-split" checked={split.value} onChange={(e: Event) => { split.value = (e.currentTarget as HTMLInputElement).checked }} />A column per machine</label>
          </div>
          {((g() as Support).failed?.length ?? 0) > 0 && <p class="ma-ask pl-note" data-testid="support-failed">{(g() as Support).failed!.length} core pieces can't be done on some machine: they're marked ✕.</p>}
          <div class="sg-wrap">
            <table class="sg" data-testid="support-grid">
              <thead>
                <tr>
                  <th class="sg-piece">{rows.value.length} of {(g() as Support).rows.length} pieces</th>
                  {columns.value.map((c) => (
                    <th key={c.ids.join()} data-testid={`support-col-${c.ids[0]}`} title={(g() as Support).pipelines.filter((p) => c.ids.includes(p.id)).map((p) => p.label).join(', ')}>
                      <div class="sg-mh">{label(c.ids)}</div>
                      <div class="sg-sum mono dim3">{sum(c.ids)}</div>
                    </th>
                  ))}
                </tr>
              </thead>
              <tbody>
                {rows.value.map((r) => (
                  <tr key={r.path} data-testid={`support-row-${r.path}`}>
                    <th class="sg-piece">
                      <button class="sg-name" onClick={() => showSource(r.file, r.line, 'Source')} title={`${r.path}\n${r.file}:${r.line}`}>{short(r.path)}</button>
                      <span class="dim3"> {r.what}</span>
                      <span class={`sg-lvl l${r.weight}`} title={r.from}>{r.level}{r.need ? ' need' : ''}</span>
                    </th>
                    {columns.value.map((c) => {
                      const cell = r.cells[c.ids[0]]
                      return (
                        <td key={c.ids.join()}>
                          {cell && <button class={`sg-o ${cell.outcome}`} data-testid={`support-cell-${r.path}-${c.ids[0]}`} aria-pressed={shown.value?.row === r && shown.value.ids === c.ids} title={cell.why} onClick={() => { shown.value = { row: r, ids: c.ids }; if (cell.file) showSource(cell.file, cell.line ?? 1, 'Source') }}>{marks[cell.outcome]}</button>}
                        </td>
                      )
                    })}
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {shown.value && (() => {
            const cell = shown.value.row.cells[shown.value.ids[0]]
            return (
              <p class="sg-why" data-testid="support-why">
                <b>{short(shown.value.row.path)}</b> on {label(shown.value.ids)}: <span class={`sg-o ${cell.outcome}`}>{words[cell.outcome]}</span> — {cell.why}
                {cell.file && <span class="mono dim3"> · {cell.file}:{cell.line}</span>}
              </p>
            )
          })()}
        </>
      )}
    </div>
  )
}

export const supportHead = () => <span class="dim3">each piece on each machine, from molten support</span>
