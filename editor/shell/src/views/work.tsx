// The Work view, for developer mode: KEEL's sprint branches, what each is for, the targets it touches, and the gate
// results and stills in the notes. Read-only: scope is set in Targets. [private]
import { onMount, state } from 'weft'
import type { Panel } from '../Dock'
import { ipc } from '../store'

type Branch = {
  name: string; at: number; subject: string; line: boolean; merged: boolean
  note: { file: string; title: string; text: string } | null
  gates: string[][]; stills: { folder: string; name: string; count: number }[]
}
type Detail = { name: string; base: string; log: { hash: string; at: number; subject: string }[]; files: number; areas: string[]; targets: string[]; classes: string[]; error?: string }
type Stills = { folder: string; pairs: { name: string; before: string; after: string }[]; shots: string[]; error?: string }

const list = state<{ branches: Branch[]; notesRoot?: string; error?: string } | null>(null)
const picked = state('')
const detail = state<Detail | null>(null)
const shown = state<Stills | null>(null)

async function load() { list.value = await ipc.invoke('work-branches') }
async function pick(name: string) {
  picked.value = name
  detail.value = null
  shown.value = null
  detail.value = await ipc.invoke('work-branch', name)
  const b = list.value?.branches.find((x) => x.name === name)
  if (b?.stills[0]) openStills(b.stills[0].folder)
}
async function openStills(folder: string) { shown.value = await ipc.invoke('work-stills', folder) }

const ago = (t: number) => {
  const m = Math.round((Date.now() - t) / 60000)
  return m < 60 ? `${m} min ago` : m < 48 * 60 ? `${Math.round(m / 60)} h ago` : `${Math.round(m / 1440)} days ago`
}
const fileUrl = (f: string) => `file://${f.split('/').map(encodeURIComponent).join('/')}`

function Row({ b }: { b: Branch }) {
  return (
    <button class={`wk-row${picked.value === b.name ? ' is' : ''}`} data-testid={`work-${b.name}`} onClick={() => pick(b.name)}>
      <span class="wk-name mono">{b.name.slice(7)}{b.line && <span class="st live"> line</span>}</span>
      <span class="wk-for">{b.note?.title || b.subject}</span>
      <span class="wk-at dim3">{ago(b.at)}{b.gates.length > 0 && ` · ${b.gates.length} checks`}{b.stills.length > 0 && ` · stills`}</span>
    </button>
  )
}

function Sprints() {
  onMount(() => { load() })
  const open = () => list.value?.branches.filter((b) => !b.merged) ?? []
  const done = () => list.value?.branches.filter((b) => b.merged) ?? []
  return (
    <div class="pb wk" data-testid="work">
      {list.value?.error && <p class="dim">{list.value.error}</p>}
      <div class="wk-head">Not on the engine line yet</div>
      <div class="wk-list">{open().map((b) => <Row key={b.name} b={b} />)}</div>
      <div class="wk-head">On the engine line</div>
      <div class="wk-list">{done().map((b) => <Row key={b.name} b={b} />)}</div>
      <div class="wk-foot">
        <span class="dim3 mono" title={list.value?.notesRoot}>Notes: {list.value?.notesRoot?.split('/').slice(-2).join('/')}</span>
        <button class="btn ghost" data-testid="work-notes" onClick={async () => { if (await ipc.invoke('work-notes-pick')) load() }}>Notes folder…</button>
        <button class="btn ghost" data-testid="work-reload" onClick={load}>Reload</button>
      </div>
    </div>
  )
}

function BranchView() {
  const b = () => list.value?.branches.find((x) => x.name === picked.value)
  return (
    <div class="pb wk" data-testid="work-branch">
      {!picked.value && <p class="dim">Pick a sprint to see what it's for and how its checks went.</p>}
      {b() && (
        <>
          <h3 class="mono">{b()!.name}</h3>
          {b()!.note ? <p data-testid="work-for"><b>{b()!.note!.title}</b> {b()!.note!.text} <button class="btn ghost" onClick={() => ipc.send('work-open', b()!.note!.file)}>Open note</button></p> : <p class="dim">No note names this branch.</p>}
          {detail.value && (
            <div data-testid="work-touches">
              <div class="wk-head">Touches</div>
              <p>{detail.value.files} files past {detail.value.base}{detail.value.targets.length > 0 && <> · targets <span class="mono">{detail.value.targets.join(', ')}</span></>}{detail.value.classes.length > 0 && <> · classes <span class="mono">{detail.value.classes.join(', ')}</span></>}</p>
              <p class="dim3 mono">{detail.value.areas.join('  ')}</p>
            </div>
          )}
          {b()!.gates.length > 0 && (
            <>
              <div class="wk-head">Checks</div>
              <table class="tbl" data-testid="work-gates"><tbody>{b()!.gates.map((g, i) => <tr key={i}>{g.map((c, j) => <td key={j}>{c}</td>)}</tr>)}</tbody></table>
            </>
          )}
          {detail.value && (
            <>
              <div class="wk-head">Commits</div>
              <div class="wk-log" data-testid="work-log">{detail.value.log.map((c) => <div key={c.hash} class="wk-c"><span class="mono dim3">{c.hash}</span> {c.subject} <span class="dim3">{ago(c.at)}</span></div>)}</div>
            </>
          )}
        </>
      )}
    </div>
  )
}

function StillsView() {
  const b = () => list.value?.branches.find((x) => x.name === picked.value)
  return (
    <div class="pb wk" data-testid="work-stills">
      {b() && b()!.stills.length > 1 && (
        <div class="wk-tabs">{b()!.stills.map((s) => <button key={s.folder} class={`btn ghost${shown.value?.folder === s.folder ? ' is' : ''}`} onClick={() => openStills(s.folder)}>{s.name} ({s.count})</button>)}</div>
      )}
      {!shown.value && <p class="dim">{b() ? 'No stills for this sprint.' : 'Pick a sprint.'}</p>}
      {shown.value?.pairs.map((p) => (
        <div key={p.name} class="wk-pair" data-testid={`work-pair-${p.name}`}>
          <figure><img src={fileUrl(p.before)} alt="" /><figcaption>Before</figcaption></figure>
          <figure><img src={fileUrl(p.after)} alt="" /><figcaption>After</figcaption></figure>
        </div>
      ))}
      <div class="wk-shots">{(shown.value?.shots ?? []).map((f) => <figure key={f} onClick={() => ipc.send('work-open', f)}><img src={fileUrl(f)} alt="" /><figcaption class="mono">{f.split('/').pop()}</figcaption></figure>)}</div>
    </div>
  )
}

export const panels: Panel[] = [
  { name: 'Sprints', view: () => <Sprints /> },
  { name: 'Branch', view: () => <BranchView /> },
  { name: 'Stills', view: () => <StillsView /> },
]
