// What's in a Molten game, for a project with no scene of its own: each kind's table at a frame of the game's replay,
// from `molten snapshot`. Read only: the game's source is where it changes. [private]
import { derived, effect, state } from 'weft'
import { core } from '../../core'
import { ipc } from '../../store'

type Table = { name: string; module: string; count: number; columns: Record<string, unknown[]> }
type Snap = { frame: number; tick: number; digest: string; replay: string; tables: Table[]; lets: Record<string, unknown> }

export const snap = state<Snap | { error: string } | 'loading' | null>(null)
/** The row picked in the game's tables, which the Inspector shows. */
export const gameRow = state<{ table: string; row: number } | null>(null)
const open = state<Record<string, boolean>>({})

let asked = 0
export async function loadSnap() {
  const mine = ++asked
  snap.value = 'loading'
  const r = await ipc.invoke('game-snapshot')
  if (mine === asked) snap.value = r
}

export const gameTables = derived(() => { const s = snap.value; return s && s !== 'loading' && !('error' in s) ? s : null })
/** The picked row's values, by column. */
export const pickedRow = derived(() => {
  const s = gameTables.value, g = gameRow.value
  const t = s && g ? s.tables.find((x) => x.name === g.table) : null
  return t && g ? { table: t.name, module: t.module, row: g.row, values: Object.entries(t.columns).map(([k, v]) => [k, v[g.row]] as const) } : null
})

const short = (v: unknown): string => {
  if (v === null || v === undefined) return '—'
  if (typeof v === 'number') return Number.isInteger(v) ? String(v) : v.toFixed(3)
  if (typeof v === 'object') return Array.isArray(v) ? `[${v.length}]` : '{…}'
  return String(v)
}
/** A row's name: its first column that reads as one. */
const nameOf = (t: Table, i: number) => {
  for (const k of ['name', 'role', 'id', 'key']) if (k in t.columns) return `${k === 'id' || k === 'key' ? `#${short(t.columns[k][i])}` : short(t.columns[k][i])}`
  return `#${i}`
}

/** Under a scene of its own (`quiet`), the game's tables show only once there are some, with a heading. */
export function GameTables({ quiet = false }: { quiet?: boolean } = {}) {
  effect(() => { if (core.value.project) { gameRow.value = null; loadSnap() } })
  return (
    <div class="gt" data-testid="game-tables">
      {quiet && (gameTables.value?.tables.length ?? 0) > 0 && <div class="gt-sec dim3">The game</div>}
      {!quiet && snap.value === 'loading' && <p class="note dim3">Reading the game…</p>}
      {!quiet && snap.value && snap.value !== 'loading' && 'error' in snap.value && <p class="note dim3" data-testid="game-tables-error">{snap.value.error}</p>}
      {gameTables.value && <p class="note dim3">At frame {gameTables.value.frame} of <span class="mono">{gameTables.value.replay}</span></p>}
      {(gameTables.value?.tables ?? []).map((t) => (
        <div key={t.name} class="gt-kind">
          <button class="gt-head" data-testid={`game-kind-${t.name}`} aria-expanded={!!open.value[t.name]} onClick={() => { open.value = { ...open.value, [t.name]: !open.value[t.name] } }}>
            <span class="gt-tw">{open.value[t.name] ? '▾' : '▸'}</span><b>{t.name}</b><span class="sp" /><span class="mono dim3">{t.count}</span>
          </button>
          {open.value[t.name] && Array.from({ length: Math.min(t.count, 200) }, (_, i) => (
            <button key={`${t.name}/${i}`} class="gt-row" data-testid={`game-row-${t.name}-${i}`} aria-selected={gameRow.value?.table === t.name && gameRow.value.row === i} onClick={() => { gameRow.value = { table: t.name, row: i } }}>
              {nameOf(t, i)}
            </button>
          ))}
        </div>
      ))}
    </div>
  )
}

/** The Inspector's view of a picked row: every column's value. */
export function GameRowFields() {
  return (
    <div class="gt-fields" data-testid="game-row-fields">
      <div class="ident"><h2 data-testid="inspector-name">{pickedRow.value?.table} {pickedRow.value?.row}</h2><span class="dim">{pickedRow.value?.module}</span></div>
      {(pickedRow.value?.values ?? []).map(([k, v]) => (
        <div key={k} class="gt-field"><span class="dim">{k}</span><span class="mono" title={typeof v === 'object' ? JSON.stringify(v) : undefined}>{short(v)}</span></div>
      ))}
    </div>
  )
}
