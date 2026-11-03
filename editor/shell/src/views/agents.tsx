import { state } from 'weft'
import type { Panel } from '../Dock'
import { image } from '../nav'
import './agents/agents.css'

const AGENTS = [
  ['Art agent', 'Making engines hotter', 'var(--ac)'],
  ['Target agent', 'Waiting: NES over budget', 'var(--am)'],
  ['Gameplay agent', 'Idle', 'var(--line2)'],
  ['Test agent', 'Replays passed', 'var(--line2)'],
]
const STEPS = [
  ['ok', 'Read ship_art and the heat rule', '2 files', '4 s'],
  ['ok', 'Changed Engine heat to 0.90', 'Live, 42 ms', '1 s'],
  ['ok', 'Replayed Fight over Earth', 'Heat stayed under its limit', '6 s'],
  ['ok', 'Checked every target', 'Fit results did not change', '9 s'],
  ['now', 'Waiting for you', 'Keep, undo or try again', ''],
]
const PERMS = [
  ['Change values', 'Allow'], ['Change code', 'Ask'], ['Run tests', 'Allow'],
  ['Open apps', 'Ask'], ['Use the mouse', 'Never'], ['Push or publish', 'Never'],
]

function Roster() {
  const sel = state(0)
  return (
    <div class="pb">
      {AGENTS.map(([a, s, c], i) => (
        <button key={a} class="row" style={{ height: '36px' }} aria-selected={sel.value === i} onClick={() => { sel.value = i }}>
          <span class="dot" style={{ background: c }} />
          <span class="t">{a}<small style={{ display: 'block', color: 'var(--tx3)', 'font-size': '10.5px' }}>{s}</small></span>
        </button>
      ))}
    </div>
  )
}

function Work() {
  let box: HTMLDivElement | undefined
  const pos = state(0.5)
  const down = state(false)
  const move = (e: PointerEvent) => {
    const r = box!.getBoundingClientRect()
    pos.value = Math.max(0, Math.min(1, (e.clientX - r.left) / r.width))
  }
  const img = image('native-fight.jpg')
  return (
    <div class="fill col">
      <div
        class="ba" ref={box} id="ba"
        onPointerDown={(e: PointerEvent) => { down.value = true; box!.setPointerCapture(e.pointerId); move(e) }}
        onPointerMove={(e: PointerEvent) => { if (down.value) move(e) }}
        onPointerUp={() => { down.value = false }}
        onPointerCancel={() => { down.value = false }}
      >
        <div class="fr"><img class="on" src={img} alt="Before" /></div>
        <div class="aft" style={{ 'clip-path': `inset(0 0 0 ${pos.value * 100}%)` }}>
          <div class="fr" style={{ '--h': '.9' }}>
            <img class="on" src={img} alt="After" />
            <div class="heat" style={{ left: '39.5%', top: '60%', width: '7%', height: '12.4%' }} />
            <div class="heat" style={{ left: '53.5%', top: '60%', width: '7%', height: '12.4%' }} />
            <div class="heat" style={{ left: '47.5%', top: '74%', width: '5%', height: '12%' }} />
          </div>
        </div>
        <i class="div" style={{ left: `${pos.value * 100}%` }} />
        <span class="lab" style={{ left: '6px' }}>Before</span>
        <span class="lab" style={{ right: '6px' }}>After</span>
      </div>
      <div class="pb">
        {STEPS.map(([c, t, s, d]) => (
          <div key={t} class={'step ' + c}>
            <i />
            <div>{t}<small>{s}</small></div>
            <span class="mono dim3">{d}</span>
          </div>
        ))}
      </div>
      <div class="acts">
        <button class="btn pri">Keep</button>
        <button class="btn">Undo</button>
        <button class="btn ghost">Try again…</button>
      </div>
    </div>
  )
}

function Allowed() {
  const levels = PERMS.map(([, v]) => state(v))
  return (
    <div class="pb">
      <div>
        {PERMS.map(([t], i) => (
          <div key={t} class="perm">
            <span>{t}</span>
            <span class="lvl">
              {['Allow', 'Ask', 'Never'].map((x) => (
                <button key={x} class={levels[i].value === x ? 'on' : ''} onClick={() => { levels[i].value = x }}>{x}</button>
              ))}
            </span>
          </div>
        ))}
      </div>
      <div class="sec" style={{ 'padding-top': '12px' }}><span>Usage today</span><span>sample</span></div>
      <div class="f"><span class="l">Own login</span><span class="v">Claude, Codex</span></div>
      <div class="meter"><i style={{ width: '38%' }} /></div>
      <p class="note">Agents run through your own command-line login. The editor never holds your key.</p>
    </div>
  )
}

export const panels: Panel[] = [
  { name: 'Agents', view: () => <Roster /> },
  {
    name: 'Work',
    view: () => <Work />,
    head: () => (<><b>Make the engines feel hotter</b><span class="sp" /><span class="dim">drag to compare</span></>),
  },
  { name: 'Allowed', view: () => <Allowed /> },
]
