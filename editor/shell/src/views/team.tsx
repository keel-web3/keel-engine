import type { Panel } from '../Dock'
import { image } from '../nav'
import './agents/agents.css'

const CHK = [
  ['42', 'Hotter engines', 'Art agent', 'now'],
  ['41', 'Dock ring moved', 'Rae', '4 min'],
  ['40', 'Pirate patrol rule', 'You', '22 min'],
  ['39', 'NES market cut', 'Target agent', '1 h'],
]
const MEM = [
  ['Team', 'NES always gets 3 pirates at most'],
  ['Team', 'Station art stays saved'],
  ['You', 'Prefer hotter engine colours'],
]
const cursor = (x: string, y: string, fill: string, bg: string, fg: string, text: string) => (
  <div class="cur" style={{ transform: `translate(${x},${y})` }}>
    <svg width="14" height="16" viewBox="0 0 14 16"><path d="M1 1l11 7-5 1.3L4.6 15z" fill={fill} stroke="#000" stroke-width=".7" /></svg>
    <span style={{ background: bg, color: fg }}>{text}</span>
  </div>
)

export const panels: Panel[] = [
  {
    name: 'Shared view',
    view: () => (
      <div class="vp fill">
        <div class="fr"><img class="on" src={image('native-station.jpg')} alt="The station, shared view" /></div>
        {cursor('46cqw', '62cqh', 'var(--tm)', 'var(--tm)', '#0c0d10', 'Rae · moving dock ring')}
        {cursor('66cqw', '14cqh', 'var(--ac)', 'var(--ac)', 'var(--onac)', 'Art agent · station panels')}
        <div class="stat">3 people here · relay 18 ms</div>
      </div>
    ),
  },
  {
    name: 'Checkpoints',
    head: () => (<span class="dim3">live changes roll up into git</span>),
    view: () => (
      <div class="pb">
        {CHK.map(([n, t, w, a]) => (
          <div key={n} class="step ok">
            <i />
            <div>{t}<small>{w}</small></div>
            <span class="mono dim3">{n} · {a}</span>
          </div>
        ))}
      </div>
    ),
  },
  {
    name: 'Memory',
    view: () => (
      <div class="pb">
        {MEM.map(([a, t]) => (
          <div key={t} class="f">
            <span class="l">{a}</span>
            <span class="v" style={{ 'font-family': 'var(--sans)', 'font-size': '12px', 'grid-column': '2/4' }}>{t}</span>
          </div>
        ))}
      </div>
    ),
  },
  {
    name: 'Bridge',
    view: () => (
      <div class="pb">
        <div class="f">
          <span class="l">Rae's agent</span>
          <span class="v dim">shared with you</span>
          <button class="btn ghost" style={{ height: '18px' }}>Use</button>
        </div>
        <p class="note">Sharing waits for a check of each provider's terms.</p>
      </div>
    ),
  },
]
