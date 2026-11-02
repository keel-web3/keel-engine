import { onMount } from 'weft'
import { on } from 'weft/browser'
import { actions, keysOf, labelOf, menuTemplate, runAction, shortcut, startActions, tip } from './actions'
import { call, connect, core, coreLabel, doc, head, opCount } from './core'
import { DockHost } from './Dock'
import { go, image, view, views } from './nav'
import { dress } from './dress'
import { allPanels } from './panels'
import { applyCursors } from './settings'
import { ipc, status } from './store'
import { flushLayouts, startWorkspaces } from './workspace'

/** Windows has no bar of its own here, so the menus open from these. Mac and Linux show the system's menus instead. */
function Menu() {
  const open = (e: MouseEvent, label: string) => {
    const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
    ipc.send('menu-open', { label, x: r.left, y: r.bottom })
  }
  return (
    <div class="menu">
      <span class="mark"><img src={image('keel-wordmark.png')} alt="KEEL" /></span>
      {menuTemplate('win').map((m) => <button key={m.label} class="mi" onClick={(e: MouseEvent) => open(e, m.label)}>{m.label}</button>)}
      <span class="sp" />
      <span class="save" data-testid="project">{core.value.name} · head {head.value}</span>
    </div>
  )
}

function Tools() {
  return (
    <div class="tools">
      <div class="tabs" role="tablist">
        {views.map((v, i) => (
          <button key={v} class="tab" role="tab" data-view={v} title={tip(`view.${v}`)} aria-selected={view.value === v} onClick={() => go(v)}>{v}<kbd>{shortcut(`view.${v}`)}</kbd></button>
        ))}
      </div>
      <span class="sp" />
      <div class="tg"><span class="dim">Target</span><button class="btn ghost">Native</button></div>
      <div class="tg"><button class="btn pri" title={tip('build.play')} onClick={() => runAction('build.play')}>▶ Play</button><button class="btn ghost">Replay</button></div>
      <div class="tg"><span class="who" style={{ 'padding-left': '4px' }}><i style={{ background: 'var(--acs)', color: 'var(--ac2)' }}>AI</i><i style={{ background: 'var(--tms)', color: 'var(--tm)' }}>RA</i><i style={{ background: 'var(--raise)' }}>YOU</i></span></div>
    </div>
  )
}

export function Dock() {
  onMount(() => {
    dress(document)
    startWorkspaces()
    startActions()
    connect()
    applyCursors()
    ;(window as any).__keel = { call, doc, head, actions, keysOf, labelOf, shortcut, tip, go }
    const flush = () => { flushLayouts().finally(() => ipc.send('flushed')) }
    ipc.on('flush', flush)
    return () => ipc.off('flush', flush)
  })
  on(window, 'pagehide', () => { flushLayouts() })
  return (
    <div class="app">
      <Menu />
      <Tools />
      <DockHost views={allPanels} />
      <div class="bar status">
        <span data-testid="core-status"><i>●</i> {coreLabel.value}</span>
        <span data-testid="head"><b>Head</b> {head.value}</span>
        <span data-testid="ops"><b>Ops</b> {opCount.value}</span>
        <span class="sp" />
        <span>{status.value}</span>
        <span class="dim3" title="Compile and Fit are sample figures"><b>Compile</b> 38 ms · <b>Fit</b> 4 of 8 pass · sample</span>
      </div>
    </div>
  )
}
