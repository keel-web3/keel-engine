// The Game menu, in developer mode: which game this project plays, builds and sets up for each target. The examples
// Molten lists, KEEL's own test games, ones opened lately, or any .mol file. [private]
import { derived, state } from 'weft'
import { render } from 'weft/dom'
import { list, refresh } from './Play'
import { popover } from './popover'
import { ipc, status } from './store'

type Game = { entry: string; label: string; about: string; kind: 'example' | 'test' | 'recent'; file: string | null; here: boolean }
type Games = { games: Game[]; privateDir: string; current: string | null }

const games = state<Games | null>(null)
const load = async () => { games.value = await ipc.invoke('game-list') }

/** The game's name for the bar: the file, or the one KEEL calls it. */
export const gameName = derived(() => {
  const e = list.value?.entry
  if (!e) return 'None'
  const known = games.value?.games.find((g) => g.entry === e)
  return known && known.kind !== 'recent' ? known.label : e.split(/[\\/]/).pop()!.replace(/\.mol$/, '')
})

async function open(entry: string, close: () => void) {
  close()
  list.value = await ipc.invoke('game-open', entry)
  status.value = list.value?.error ? `Couldn't open it: ${list.value.error}` : `Playing ${gameName.value}`
  await load()
}

function Menu({ close }: { close: () => void }) {
  const row = (g: Game) => (
    <button key={g.entry} class={`gm-row${g.entry === games.value?.current ? ' is' : ''}`} data-testid={`game-${g.entry}`} disabled={!g.here} title={g.file ?? ''} onClick={() => open(g.entry, close)}>
      <span class="gm-name">{g.label}{g.entry === games.value?.current && <span class="gm-now"> · open</span>}</span>
      <span class="gm-about">{g.here ? g.about : 'Not found'}</span>
    </button>
  )
  const pickFile = async () => {
    const file = await ipc.invoke('game-pick-file')
    if (file) await open(file, close)
  }
  const pickPrivate = async () => {
    if (await ipc.invoke('game-private-pick')) await load()
  }
  const of = (kind: Game['kind']) => games.value?.games.filter((g) => g.kind === kind) ?? []
  return (
    <div class="pm gm" data-testid="game-menu">
      <div class="pm-head">Examples</div>
      {of('example').length === 0 && <div class="pm-empty">None found. The private repo's folder adds its examples.</div>}
      {of('example').map(row)}
      <div class="pm-head">KEEL's test games</div>
      {of('test').map(row)}
      {of('recent').length > 0 && <div class="pm-head">Opened lately</div>}
      {of('recent').map(row)}
      <div class="gm-foot">
        <button class="pm-install" data-testid="game-pick-file" onClick={pickFile}>Open a .mol file…</button>
        <button class="pm-install" data-testid="game-private" title={games.value?.privateDir || 'Not chosen yet'} onClick={pickPrivate}>{games.value?.privateDir ? 'Private repo folder…' : 'Choose the private repo…'}</button>
      </div>
    </div>
  )
}

async function openMenu(e: MouseEvent) {
  const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
  await load()
  popover(340, 400, Math.round(r.bottom + 4), (host, close) => render(() => <Menu close={close} />, host), Math.max(8, Math.round(r.left)))
}

export function GameButton() {
  return (
    <div class="tg"><span class="dim">Game</span><button class="btn ghost" data-testid="game-pick" title="Which game this project plays" onClick={openMenu}>{gameName.value} ▾</button></div>
  )
}

export async function startGames() {
  await load()
  if (!list.value) await refresh()
}
