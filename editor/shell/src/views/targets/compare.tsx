// Compare: two or more targets side by side, row by row: the same ships' art, what each machine forces, what the game
// sets for it, and its budgets, with what differs from the first marked. [private]
import { derived, effect, onMount, state } from 'weft'
import { revealPanel } from '../../Dock'
import { Thumb } from './grid'
import { classLabel, fits, hasPictures, layers, loadLayers, loadMachines, machines, pick, type Layers } from './live'

const saved = () => { try { return JSON.parse(localStorage.getItem('keel.targets.compare') ?? '') as string[] } catch { return ['gbc', 'nes', 'ps1', 'n64'] } }
const chosen = state<string[]>(saved())
const onlyDiff = state(false)
function toggle(id: string) {
  chosen.value = chosen.value.includes(id) ? chosen.value.filter((x) => x !== id) : [...chosen.value, id]
  try { localStorage.setItem('keel.targets.compare', JSON.stringify(chosen.value)) } catch {}
}

const bytes = (n: number) => (n >= 1 << 20 ? `${+(n / (1 << 20)).toFixed(2)} MB` : n >= 1024 ? `${+(n / 1024).toFixed(1)} KB` : `${n} B`)
const sized = (k: string, n: number) => (['rom', 'ram', 'wram', 'vram', 'texture'].includes(k) ? bytes(n) : n.toLocaleString('en-US'))
const budgetName: Record<string, string> = { rom: 'Image size', ram: 'Memory', wram: 'Work memory', texture: 'Texture memory', tris: 'Triangles a frame', lines: 'Scanlines a tick', tiles: 'Tiles', sprites: 'Sprites', palettes: 'Sprite palettes', backdrop: 'Backdrop tiles' }
/** A ship's art fix in a few words. */
const shipWords = (fields: { name: string; value: string }[]) => {
  const f = Object.fromEntries(fields.map((x) => [x.name, x.value]))
  return [f.view && `${f.view} view${f.view === 'one' ? '' : 's'}`, f.mesh && Number(f.mesh) > 0 && `${f.mesh} triangles near, ${f.far} far`, f.mesh === '0' && 'views only', f.size && `${f.size} px`, f.colours && `${f.colours} colours`].filter(Boolean).join(' · ')
}

type Row = { name: string; cells: string[]; group: string }
function rows(ls: Layers[]): Row[] {
  const out: Row[] = []
  const add = (group: string, name: string, cell: (l: Layers) => string) => out.push({ group, name, cells: ls.map(cell) })
  add('Machine', 'Class', (l) => l.forced.cls?.label ?? classLabel[l.target.cls] ?? l.target.cls)
  add('Machine', 'Art style', (l) => l.forced.profile?.art?.style ?? 'no rules yet')
  add('Machine', 'Numbers', (l) => l.forced.cls?.numbers ?? '')
  const keys = [...new Set(ls.flatMap((l) => Object.keys(l.forced.profile?.budgets ?? {})))]
  for (const k of keys) add('Budget', budgetName[k] ?? k, (l) => { const n = l.forced.profile?.budgets?.[k]; return n === undefined ? '—' : sized(k, n) })
  add('Game', 'Built from', (l) => [...new Set(l.game?.applied.map((s) => s.name) ?? [])].join(' + ') || 'the game as it is')
  const ships = [...new Set(ls.flatMap((l) => l.game?.final.filter((f) => f.kind === 'art').map((f) => f.fields.find((x) => x.name === 'as')?.value ?? f.path) ?? []))]
  for (const name of ships) {
    add('Ships', name, (l) => {
      const f = l.game?.final.find((x) => (x.fields.find((y) => y.name === 'as')?.value ?? x.path) === name)
      return f ? `${shipWords(f.fields)}${f.layer === 'machine' ? ' (own)' : ''}` : '—'
    })
  }
  for (const k of ['rom', 'tris', 'sprites', 'tiles']) {
    if (!ls.some((l) => { const f = fits.value[l.target.id]; return f && f !== 'loading' && f.limits?.some((m) => m.name === k) })) continue
    add('Measured', `${budgetName[k]} used`, (l) => { const f = fits.value[l.target.id]; const m = f && f !== 'loading' ? f.limits?.find((x) => x.name === k) : null; return m && m.used !== null ? `${sized(k, m.used)} of ${sized(k, m.budget)}` : '—' })
  }
  return out
}

export const compareHead = () => <span class="st live">side by side</span>

export function Compare() {
  onMount(() => { if (!machines.value.length) loadMachines() })
  effect(() => { for (const id of chosen.value) loadLayers(id) })
  const ls = derived(() => chosen.value.map((id) => layers.value[id]).filter((l): l is Layers => !!l && l !== 'loading' && !l.error))
  const table = derived(() => rows(ls.value))
  const differs = (r: Row) => r.cells.some((c) => c !== r.cells[0])
  // One table row each: a group's heading before its first row.
  const lines = derived(() => table.value.filter((r) => !onlyDiff.value || differs(r)).flatMap((r, i, all) => [
    ...(i === 0 || all[i - 1].group !== r.group ? [{ key: `g-${r.group}`, group: r.group }] : []),
    { key: `${r.group}-${r.name}`, row: r, group: undefined },
  ]))
  return (
    <div class="pb ma tcmp" data-testid="compare">
      <div class="scrub">
        <span class="dim">Pick the targets to set side by side.</span>
        <span class="sp" />
        <label class="cmp-only"><input type="checkbox" data-testid="compare-only" checked={onlyDiff.value} onChange={(e: Event) => { onlyDiff.value = (e.currentTarget as HTMLInputElement).checked }} />Only what differs</label>
      </div>
      <div class="cmp-pick">
        {machines.value.filter((m) => hasPictures(m.cls) || chosen.value.includes(m.id)).map((m) => (
          <button key={m.id} class={`cmp-chip${chosen.value.includes(m.id) ? ' on' : ''}`} data-testid={`compare-${m.id}`} aria-pressed={chosen.value.includes(m.id)} onClick={() => toggle(m.id)}>{m.label}</button>
        ))}
      </div>
      {chosen.value.length < 2 && <p class="note dim3">Pick two or more targets.</p>}
      {ls.value.length > 0 && (
        <div class="cmp-wrap">
          <table class="cmp-t" data-testid="compare-table">
            <thead>
              <tr><th />{ls.value.map((l) => <th key={l.target.id}><button class="cmp-col" title="Set it up" onClick={() => { pick(l.target.id); revealPanel('Setup') }}>{l.target.label}</button></th>)}</tr>
              <tr class="cmp-art"><th>Art</th>{ls.value.map((l) => <td key={l.target.id}><div class="im">{hasPictures(l.target.cls) ? <Thumb id={l.target.id} /> : <span class="dim3">No pictures yet</span>}</div></td>)}</tr>
            </thead>
            <tbody>
              {lines.value.map((x) => (x.group !== undefined ? (
                <tr key={x.key} class="cmp-group"><th colSpan={ls.value.length + 1}>{x.group}</th></tr>
              ) : (
                <tr key={x.key} class={differs(x.row!) ? 'differs' : ''} data-testid={`compare-row-${x.row!.name}`}>
                  <th>{x.row!.name}</th>
                  {x.row!.cells.map((c, k) => <td key={k} class={k > 0 && c !== x.row!.cells[0] ? 'cmp-diff' : ''}>{c}</td>)}
                </tr>
              )))}
            </tbody>
          </table>
          <p class="note dim3">Marked: differs from {ls.value[0].target.label}. Measured rows appear once a target's budgets are checked in Setup.</p>
        </div>
      )}
    </div>
  )
}
