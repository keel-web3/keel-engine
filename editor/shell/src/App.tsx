import { onMount } from 'weft'
import { on } from 'weft/browser'
import { DockHost } from './Dock'
import { go, image, view, views } from './nav'
import { dress } from './dress'
import { ipc, status } from './store'
import { panels as agents } from './views/agents'
import { panels as data } from './views/data'
import { panels as flow } from './views/flow'
import { panels as plan } from './views/plan'
import { panels as recipe } from './views/recipe'
import { panels as scene } from './views/scene'
import { panels as targets } from './views/targets'
import { panels as team } from './views/team'
import { panels as tests } from './views/tests'

const all = [...scene, ...flow, ...recipe, ...targets, ...tests, ...agents, ...team, ...plan, ...data]
const menus = ['File', 'Edit', 'Scene', 'Build', 'Agents', 'Window', 'Help']

function Menu() {
  const open = (e: MouseEvent, label: string) => {
    const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
    ipc.send('menu-open', { label, x: r.left, y: r.bottom })
  }
  return (
    <div class="menu">
      <span class="mark"><img src={image('keel-wordmark.png')} alt="KEEL" /></span>
      {menus.map((m) => <button key={m} class="mi" onClick={(e: MouseEvent) => open(e, m)}>{m}</button>)}
      <span class="sp" />
      <span class="save">orbit-run · checkpoint 41 · saved</span>
    </div>
  )
}

function Tools() {
  return (
    <div class="tools">
      <div class="tabs" role="tablist">
        {views.map((v, i) => (
          <button key={v} class="tab" role="tab" data-view={v} aria-selected={view.value === v} onClick={() => go(v)}>{v}<kbd>{i + 1}</kbd></button>
        ))}
      </div>
      <span class="sp" />
      <div class="tg"><span class="dim">Target</span><button class="btn ghost">Native</button></div>
      <div class="tg"><button class="btn pri">▶ Play</button><button class="btn ghost">Replay</button></div>
      <div class="tg"><span class="who" style={{ 'padding-left': '4px' }}><i style={{ background: 'var(--acs)', color: 'var(--ac2)' }}>AI</i><i style={{ background: 'var(--tms)', color: 'var(--tm)' }}>RA</i><i style={{ background: 'var(--raise)' }}>YOU</i></span></div>
    </div>
  )
}

export function Dock() {
  onMount(() => {
    dress(document)
    const links: Record<string, () => void> = { tests: () => go('tests'), agents: () => go('agents'), plan: () => go('plan'), play: () => go('scene') }
    const command = (_e: unknown, name: string) => links[name]?.()
    ipc.on('command', command)
    return () => ipc.off('command', command)
  })
  on(window, 'keydown', (e: KeyboardEvent) => {
    if ((e.target as HTMLElement).matches('input,textarea') || e.metaKey || e.ctrlKey || e.altKey) return
    const i = Number(e.key) - 1
    if (views[i]) go(views[i])
  })
  return (
    <div class="app">
      <Menu />
      <Tools />
      <DockHost views={all} />
      <div class="bar status"><span><i>●</i> Live session</span><span><b>Compile</b> 38 ms</span><span><b>Fit</b> 4 of 8 pass</span><span class="sp" /><span>{status.value}</span><span class="dim3">sample figures</span></div>
    </div>
  )
}
