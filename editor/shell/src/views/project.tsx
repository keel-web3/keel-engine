// Flow and Code for a real project: its own Molten files, read through `molten project` and `molten lsp`. [private]
import { effect, state } from 'weft'
import { core } from '../core'
import { ipc, nodeRequire } from '../store'
import { Source } from './targets/source'
import { showSource, source } from './targets/live'

const path = nodeRequire('node:path')
type Info = { files?: string[]; modules?: { name: string; file: string; own: boolean }[]; error?: string } | null
type Sym = { name: string; kind: number; range?: any; selectionRange?: any; location?: any; children?: Sym[] }
type Mod = { file: string; name: string; syms: Sym[] }

const info = state<Info>(null)
const mods = state<Mod[] | 'loading'>([])
const lineOf = (x: Sym) => (x.selectionRange ?? x.range ?? x.location.range).start.line + 1
const abs = (f: string) => (path.isAbsolute(f) ? f : path.join(core.value.project, f))

/** The project's files and, for Flow, what each declares. Read again when another project opens. */
async function load() {
  const at = core.value.project
  info.value = at ? await ipc.invoke('project-info') : null
  if (core.value.project !== at) return
  const own = (info.value?.modules ?? []).filter((m) => m.own)
  mods.value = 'loading'
  const read = await Promise.all(own.map(async (m) => ({ file: abs(m.file), name: m.name, syms: (await ipc.invoke('lsp-symbols', abs(m.file))) ?? [] })))
  if (core.value.project === at) mods.value = read
}
effect(() => { core.value.project; load() })
ipc.on('play-list', () => { if (core.value.project) load() })

export function ProjectCode() {
  const files = () => (info.value?.files ?? []).map(abs)
  return (
    <div class="fill col" data-testid="project-code">
      <div class="code-files" data-testid="code-files">
        {files().map((f) => <button key={f} data-testid={`code-file-${path.basename(f)}`} aria-selected={source.value?.file === f} onClick={() => showSource(f, 1, 'Code')}>{path.basename(f)}</button>)}
        {info.value && !files().length && <span class="dim3">{info.value.error ?? 'This project has no Molten files yet.'}</span>}
      </div>
      <Source hint="Pick a file above to read it." />
    </div>
  )
}

// What `molten lsp` calls each declaration, by its symbol kind.
const groups: [string, number[]][] = [['Kinds', [5, 23]], ['Faces', [11]], ['Events', [24]], ['Functions', [12]]]

export function ProjectFlow() {
  const go = (file: string, line: number) => showSource(file, line, 'Code')
  return (
    <div class="flow-list" data-testid="project-flow">
      {mods.value === 'loading' && <p class="note dim3">Reading the game…</p>}
      {mods.value !== 'loading' && !mods.value.length && <p class="note dim3">This project has no Molten modules of its own yet.</p>}
      {mods.value !== 'loading' && mods.value.map((m) => (
        <div key={m.file}>
          <div class="flow-mod">{m.name} <span class="mono">{path.basename(m.file)}</span></div>
          {groups.map(([label, kinds]) => {
            const list = m.syms.filter((x) => kinds.includes(x.kind))
            return list.length ? (
              <div key={label}>
                <div class="dim3 flow-sub">{label}</div>
                {list.map((x) => (
                  <button key={`${x.name}@${lineOf(x)}`} class="flow-item flow-sub" data-testid={`flow-${m.name}-${x.name}`} onClick={() => go(m.file, lineOf(x))}>
                    <b>{x.name}</b>
                    {(x.children?.length ?? 0) > 0 && <span class="dim3">{x.children!.filter((c) => c.kind === 8).length} fields{x.children!.some((c) => c.kind !== 8) ? ` · ${x.children!.filter((c) => c.kind !== 8).map((c) => c.name).slice(0, 6).join(', ')}` : ''}</span>}
                    <span class="mono dim3">:{lineOf(x)}</span>
                  </button>
                ))}
              </div>
            ) : null
          })}
        </div>
      ))}
    </div>
  )
}
