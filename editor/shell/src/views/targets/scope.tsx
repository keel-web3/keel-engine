// Which targets a change is for: every target, a group, a class, one machine, or a filter on their facts. Shows the
// targets it reaches before anything is written. Global is the first choice, and the last one used comes back. [private]
import { effect, state, untrack } from 'weft'
import { ipc } from '../../store'
import { classLabel, machines } from './live'

/** `all`, a group's name, `class`, `machine`, or `where FILTER`. */
export type Scope = string
export const groups: [string, string][] = [['3d', '3D'], ['2d', '2D'], ['retro', 'Retro'], ['handheld', 'Handheld']]
const KEY = 'keel.targets.scope'

export function lastScope(): Scope {
  try { return localStorage.getItem(KEY) || 'all' } catch { return 'all' }
}
export function rememberScope(s: Scope) {
  try { localStorage.setItem(KEY, s) } catch {}
}

/** A scope as the section it writes: `target all`, `target 3d`, `target where bits <= 8`. */
export function sectionOf(s: Scope, id: string, section: string | null | undefined) {
  return s === 'machine' ? id : s === 'class' ? section ?? '' : s
}

/** The targets a scope reaches, by id, from Molten. */
export async function reachOf(s: Scope, id: string): Promise<{ targets?: string[]; error?: string }> {
  return ipc.invoke('setup-covers', s, id)
}

export function ScopePicker({ id, scope, onChange }: { id: () => string; scope: () => Scope; onChange: (s: Scope) => void }) {
  const t = () => machines.value.find((m) => m.id === id())
  const filter = state(untrack(() => { const s = scope(); return s.startsWith('where ') ? s.slice(6) : '' }))
  const reach = state<{ targets?: string[]; error?: string } | null>(null)
  let asked = 0
  effect(() => {
    const s = scope(), at = id()
    const mine = ++asked
    reach.value = null
    reachOf(s, at).then((r) => { if (mine === asked) reach.value = r })
  })
  const choose = (s: Scope) => { rememberScope(s); onChange(s) }
  const radio = (s: Scope, label: any, note: string, test: string) => (
    <label key={test}><input type="radio" name="su-scope" data-testid={`setup-scope-${test}`} checked={scope() === s} onChange={() => choose(s)} />{label} <span class="dim3">{note}</span></label>
  )
  const names = () => (reach.value?.targets ?? []).map((x) => machines.value.find((m) => m.id === x)?.label ?? x)
  return (
    <div class="su-scope sc" role="radiogroup" aria-label="Which targets" data-testid="scope-picker">
      <span class="dim">For</span>
      {radio('all', 'Every target', 'target all', 'all')}
      {groups.map(([g, label]) => radio(g, `${label} targets`, `target ${g}`, g))}
      {t() && radio('class', `Every ${classLabel[t()!.cls] ?? t()!.cls} machine`, `target ${t()!.section ?? ''}`, 'class')}
      {t() && radio('machine', `${t()!.label} only`, `target ${t()!.id}`, 'machine')}
      <label class="sc-where">
        <input type="radio" name="su-scope" data-testid="setup-scope-where" checked={scope().startsWith('where ')} onChange={() => choose(`where ${filter.value || 'bits <= 8'}`)} />Where
        <input class="mono" data-testid="scope-filter" placeholder="bits <= 8 and height <= 240" value={filter.value}
          onInput={(e: Event) => { filter.value = (e.currentTarget as HTMLInputElement).value }}
          onKeyDown={(e: KeyboardEvent) => { if (e.key === 'Enter' && filter.value.trim()) choose(`where ${filter.value.trim()}`) }}
          onBlur={() => { if (filter.value.trim() && scope().startsWith('where ')) choose(`where ${filter.value.trim()}`) }} />
      </label>
      <p class="sc-reach" data-testid="scope-reach">
        {reach.value === null ? <span class="dim3">Finding the targets it reaches…</span>
          : reach.value.error ? <span class="ma-ask">{reach.value.error}</span>
          : <><b>Reaches {names().length}:</b> <span class="dim">{names().join(', ')}</span></>}
      </p>
    </div>
  )
}
