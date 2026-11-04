// The Pipelines matrix: every target, grouped by class, against what the machine forces and what the game's sections
// set, require or cut, with the section that wins for each. Pick a scope to see the targets it reaches, then make the
// next change for that scope in Setup. Each cell opens its line in Source. [private]
import { derived, onMount, state } from 'weft'
import { revealPanel } from '../../Dock'
import { ipc } from '../../store'
import { fits, machines, pick, showSource } from './live'
import { groups, lastScope, reachOf, rememberScope, type Scope } from './scope'
import { config, DeterministicCell, loadConfig, Refused, WeightCell } from './settings'

type Cell = { section: string; filter: string; layer: 'all' | 'group' | 'class' | 'machine'; file: string; line: number; fields: string; over: string | null }
type Row = { key: string; kind: 'fix' | 'generate' | 'piece' | 'require'; label: string; cells: Record<string, Cell> }
type Target = { id: string; label: string; cls: string; section: string | null; facts: Record<string, unknown>; builds: boolean }
type Data = { entry: string | null; classes: { id: string; label: string; section: string | null; art: string; generate: string }[]; targets: Target[]; rows: Row[]; error?: string }

const data = state<Data | null>(null)
const scope = state<Scope>(lastScope())
const reach = state<{ targets?: string[]; error?: string } | null>(null)
const only = state(true)
const filter = state('')

async function load() { data.value = await ipc.invoke('setup-pipelines') }
async function reachFor(s: Scope, id: string) {
  scope.value = s
  reach.value = null
  reach.value = await reachOf(s, id)
}
ipc.on('play-list', () => { if (data.value) load() })

const sectionWord = (c: Cell) => (c.layer === 'all' ? 'all' : c.section === 'where' ? 'where' : c.section)
const titleOf = (c: Cell, t: Target) => [`target ${c.section === 'where' ? `where ${c.filter}` : c.section}`, c.fields, c.over ? `over target ${c.over}` : '', `${c.file.split('/').pop()}:${c.line}`, t.builds ? '' : 'Checked for this target, not in its build yet'].filter(Boolean).join(' · ')

function Matrix() {
  const d = () => data.value!
  const shown = derived(() => {
    const ids = reach.value?.targets
    return (d().targets ?? []).filter((t) => !only.value || !ids || ids.includes(t.id))
  })
  const byClass = derived(() => d().classes.map((c) => ({ c, ts: shown.value.filter((t) => t.cls === c.id) })).filter((g) => g.ts.length))
  // The columns in their classes' order, so each class heading stands over its own targets.
  const cols = derived(() => byClass.value.flatMap((g) => g.ts))
  const inScope = (id: string) => !!reach.value?.targets?.includes(id)
  const over = (id: string) => { const f = fits.value[id]; return !!f && f !== 'loading' && !f.error && f.limits.some((m) => m.used !== null && m.used > m.budget) }
  const cell = (r: Row, t: Target) => {
    const c = r.cells[t.id]
    if (!c) return <td key={t.id} class={`pl-c${inScope(t.id) ? ' in' : ''}`}><span class="pl-none" data-testid={`pl-${r.key}-${t.id}`}>—</span></td>
    const word = r.kind === 'require' ? 'required' : sectionWord(c)
    return (
      <td key={t.id} class={`pl-c${inScope(t.id) ? ' in' : ''}`}>
        <button class={`pl-chip ${c.layer}${t.builds ? '' : ' check'}${r.kind === 'require' ? ' need' : ''}`} data-testid={`pl-${r.key}-${t.id}`} title={titleOf(c, t)} onClick={() => showSource(c.file, c.line)}>{word}</button>
      </td>
    )
  }
  const forced = (what: 'art' | 'generate', t: Target) => {
    const cls = d().classes.find((c) => c.id === t.cls)
    return <td key={t.id} class={`pl-c${inScope(t.id) ? ' in' : ''}`}><span class="pl-chip forced" title={cls?.[what] ?? ''}>machine</span></td>
  }
  // One list of rows, each with a key of its own: group titles, what machines force, and what the game sets.
  type Line = { key: string; title?: string; forced?: 'art' | 'generate'; label?: string; row?: Row; setting?: 'deterministic' | 'weight' }
  const lines = derived(() => {
    const out: Line[] = [{ key: 'g:forced', title: 'Forced by the machine' }, { key: 'f:art', forced: 'art', label: 'Art rules' }, { key: 'f:generate', forced: 'generate', label: 'Generation' }]
    // A game with a molten.json of its own keeps its settings there, per target.
    if (config.value && !config.value.error) out.push({ key: 'g:config', title: 'Set in molten.json' }, { key: 's:det', setting: 'deterministic', label: 'Deterministic' }, { key: 's:weight', setting: 'weight', label: 'Default weight' })
    const set = d().rows.filter((r) => r.kind !== 'require'), need = d().rows.filter((r) => r.kind === 'require')
    if (set.length) out.push({ key: 'g:set', title: 'Set by your game' }, ...set.map((r) => ({ key: r.key, row: r })))
    if (need.length) out.push({ key: 'g:need', title: 'Required' }, ...need.map((r) => ({ key: r.key, row: r })))
    return out
  })
  const line = (l: Line) => (l.title ? <tr key={l.key} class="pl-group"><th colSpan={cols.value.length + 1}>{l.title}</th></tr>
    : l.setting ? <tr key={l.key} class="pl-config" data-testid={`pl-row-${l.key}`}><th class="pl-k">{l.label}</th>{cols.value.map((t) => (l.setting === 'deterministic' ? <DeterministicCell key={t.id} id={t.id} /> : <WeightCell key={t.id} id={t.id} />))}</tr>
    : l.forced ? <tr key={l.key} class="pl-forced"><th class="pl-k">{l.label}</th>{cols.value.map((t) => forced(l.forced!, t))}</tr>
    : <tr key={l.key} data-testid={`pl-row-${l.key}`}><th class="pl-k mono" title={l.row!.label}>{l.row!.label}</th>{cols.value.map((t) => cell(l.row!, t))}</tr>)
  return (
    <div class="pl-wrap">
      <table class="pl" data-testid="pipelines-table">
        <thead>
          <tr><th />{byClass.value.map((g) => <th key={g.c.id} colSpan={g.ts.length} class="pl-cls" title={g.c.art}>{g.c.label}</th>)}</tr>
          <tr><th />{cols.value.map((t) => (
            <th key={t.id} class={`pl-t${inScope(t.id) ? ' in' : ''}${over(t.id) ? ' over' : ''}`} data-testid={`pl-col-${t.id}`} title={`${t.label}${over(t.id) ? ' · over a budget' : ''}`}>
              <button onClick={() => { pick(t.id); revealPanel('Setup') }}>{t.id}</button>
            </th>
          ))}</tr>
        </thead>
        <tbody>{lines.value.map(line)}</tbody>
      </table>
    </div>
  )
}

export function Pipelines() {
  onMount(() => { load(); loadConfig(); const first = machines.value[0]?.id ?? 'gbc'; reachFor(scope.value, first) })
  const firstOf = (cls: string) => data.value?.targets.find((t) => t.cls === cls)?.id ?? ''
  const reachKey = state('')
  const chip = (s: Scope, label: string, id = machines.value[0]?.id ?? 'gbc', test = s) => (
    <button key={test} class={`cmp-chip${scope.value === s && (s !== 'class' || reachKey.value === id) ? ' on' : ''}`} data-testid={`pl-scope-${test}`} onClick={() => { reachKey.value = id; reachFor(s, id) }}>{label}</button>
  )
  const use = () => {
    rememberScope(scope.value)
    if (scope.value === 'class' || scope.value === 'machine') pick(reachKey.value)
    revealPanel('Setup')
  }
  return (
    <div class="pb pl-pb" data-testid="pipelines">
      <div class="cmp-pick">
        {chip('all', 'All')}
        {groups.map(([g, label]) => chip(g, label))}
        {(data.value?.classes ?? []).filter((c) => firstOf(c.id)).map((c) => chip('class', c.label, firstOf(c.id), `class-${c.id}`))}
        <input class="mono pl-where" data-testid="pl-filter" placeholder="where bits <= 8 and height <= 240" value={filter.value}
          onInput={(e: Event) => { filter.value = (e.currentTarget as HTMLInputElement).value }}
          onKeyDown={(e: KeyboardEvent) => { if (e.key === 'Enter' && filter.value.trim()) reachFor(`where ${filter.value.trim().replace(/^where\s+/, '')}`, machines.value[0]?.id ?? 'gbc') }} />
        <label class="cmp-only"><input type="checkbox" data-testid="pl-only" checked={only.value} onChange={(e: Event) => { only.value = (e.currentTarget as HTMLInputElement).checked }} />Only these</label>
      </div>
      <div class="pl-scope" data-testid="pl-reach">
        {reach.value === null ? <span class="dim3">Finding the targets…</span> : reach.value.error ? <span class="ma-ask">{reach.value.error}</span> : (
          <>
            <b>{reach.value.targets!.length} targets</b>
            <span class="dim">{scope.value === 'all' ? 'Every target' : scope.value.startsWith('where ') ? scope.value : scope.value === 'class' ? 'One class' : `The ${scope.value} group`}</span>
            <button class="btn" data-testid="pl-use" onClick={use} title="The next change in Setup is for this scope">Change for these…</button>
          </>
        )}
      </div>
      <Refused />
      {!data.value ? <p class="dim3 pl-note">Reading the targets…</p> : data.value.error ? <p class="ma-ask pl-note">{data.value.error}</p> : <Matrix />}
      {data.value && !data.value.error && !data.value.entry && <p class="dim3 pl-note">This project has no game yet, so only what the machines force shows.</p>}
    </div>
  )
}

export const pipelinesHead = () => <span class="dim3">every target against what's set for it, and where</span>
