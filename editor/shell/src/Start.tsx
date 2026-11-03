// The start screen, up while no project is open: a new project, one from disk, one opened lately, or a copy of an
// example that's the user's own from then on. [private]
import { onMount, state } from 'weft'
import { askText } from './Dialog'
import { image } from './nav'
import { ipc, status } from './store'

type Recent = { dir: string; name: string; title: string; molten: boolean }
export type Example = { id: string; title: string; text: string; folder: string; thumbnail: string }

const recent = state<Recent[]>([])
/** The examples `molten examples` lists. The File menu reads them too. */
export const examples = state<Example[] | null>(null)
const problem = state('')

export async function loadExamples() {
  const r = await ipc.invoke('project-examples')
  examples.value = r.examples
}

export async function loadStart() {
  recent.value = await ipc.invoke('project-recent')
  await loadExamples()
}

/** Opens an example from its own folder, as any project opens. */
export async function openExample(x: Example) {
  problem.value = ''
  await ipc.invoke('project-open', x.folder)
}

/** Asks where KEEL's games are (the private repo), so Molten lists its examples. */
export async function findGames() {
  if (await ipc.invoke('game-private-pick')) await loadExamples()
}

/** Asks for a name and a place, then makes the project with `molten new` and opens it. */
export async function newProject(example?: Example) {
  problem.value = ''
  const title = await askText(example ? `Start from ${example.title}` : 'New project', 'Name', (s) => /\w/.test(s), example ? `My ${example.title}` : 'My game')
  if (!title) return
  const folder = title.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '') || 'my-game'
  const dir = await ipc.invoke('project-new-pick', folder)
  if (!dir) return
  const r = await ipc.invoke('project-new', { dir, title, example: example?.id })
  if (r.error) problem.value = r.error
  else status.value = `Made ${title}`
}

export async function openRecent(dir: string) {
  problem.value = ''
  await ipc.invoke('project-open', dir)
}

const fileUrl = (f: string) => `file://${f.split('/').map(encodeURIComponent).join('/')}`

export function Start({ open }: { open: () => void }) {
  onMount(() => { loadStart() })
  return (
    <div class="start" data-testid="start">
      <div class="st-in">
        <img class="st-mark" src={image('keel-wordmark.png')} alt="KEEL" />
        <h1 class="st-h">Start your game</h1>
        <div class="st-acts">
          <button class="btn pri" data-testid="start-new" onClick={() => newProject()}>New project</button>
          <button class="btn" data-testid="start-open" onClick={open}>Open project…</button>
        </div>
        {problem.value && <p class="st-err" data-testid="start-problem">{problem.value}</p>}
        {recent.value.length > 0 && <div class="st-head">Opened lately</div>}
        {recent.value.length > 0 && (
          <div class="st-list" data-testid="start-recent">
            {recent.value.map((p) => (
              <button key={p.dir} class="st-row" data-testid={`start-recent-${p.name}`} title={p.dir} onClick={() => openRecent(p.dir)}>
                <span class="st-name">{p.title}</span><span class="st-dir mono">{p.dir}</span>
              </button>
            ))}
          </div>
        )}
        <div class="st-head">Examples</div>
        {examples.value === null && <p class="dim3">Looking for examples…</p>}
        {examples.value?.length === 0 && (
          <p class="dim3" data-testid="start-no-examples">
            No examples found. <button class="btn" data-testid="start-find-games" onClick={findGames}>Find KEEL's games folder…</button>
          </p>
        )}
        <div class="st-ex" data-testid="start-examples">
          {(examples.value ?? []).map((x) => (
            <div key={x.id} class="st-card" data-testid={`start-example-${x.id}`}>
              {x.thumbnail ? <img class="st-thumb" src={fileUrl(x.thumbnail)} alt="" /> : <div class="st-thumb" />}
              <b>{x.title}</b>
              <span class="dim">{x.text}</span>
              <div class="st-card-acts">
                <button class="btn pri" data-testid={`start-open-${x.id}`} title={x.folder} onClick={() => openExample(x)}>Open</button>
                <button class="btn" data-testid={`start-from-${x.id}`} onClick={() => newProject(x)}>Start a copy</button>
              </div>
            </div>
          ))}
        </div>
      </div>
    </div>
  )
}
