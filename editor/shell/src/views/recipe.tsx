import { state, derived } from 'weft'
import type { Panel } from '../Dock'
import { go, image } from '../nav'

// [x%, y%, name, starting mode]
const PARTS: [number, number, string, string][] = [
  [35.5, 35, 'Engine pod', 'Pinned'],
  [44, 25, 'Fins', 'Seeded'],
  [84, 57, 'Wings', 'Seeded'],
  [50, 58, 'Hull', 'Saved'],
  [50, 87, 'Thrust flame', 'Agent'],
  [70, 28, 'Cannons', 'Edited'],
]
const MODES = ['Seeded', 'Pinned', 'Saved', 'Edited', 'Agent']
const NOTE: Record<string, string> = {
  Seeded: 'Made by the recipe for any seed. Nothing stored.',
  Pinned: 'The recipe still makes it, but this seed is locked.',
  Saved: 'Saved as real data. It no longer changes with the seed.',
  Edited: 'Saved after a change by hand or in Blender.',
  Agent: 'An agent made this. It stays marked until you keep it.',
}
const LEVELS: [string, string, string][] = [
  ['full', 'ship.jpg', 'Native, web'],
  ['low', 'lv-low.png', 'N64, PS1'],
  ['sprite', 'lv-sprite.png', 'DS, 16-bit'],
  ['tiles', 'lv-tiles.png', 'NES, Game Boy'],
]
const SEEDS = [0, 40, 110, 170, 210, 280].map((hue, i) => ({ hue, i, code: '0x' + (0x3a91 + i * 417).toString(16).toUpperCase() }))
const ANIMS: [string, number][] = [['Idle', 2], ['Bank left', 0.8], ['Fire', 0.4], ['Dock', 3.2]]
const OUT_DEFAULT = 'Make model saves this seed as game data. Download gives a GLB file. Neither touches the recipe.'

// Shared by the three panels, which can live in different windows.
const part = state(0)
const mode = state(PARTS[0][3])
const level = state(0)
const seed = state(0)
const anim = state(0)
const playing = state(false)
const time = state(0)
const outNote = state(OUT_DEFAULT)
let shipImg: HTMLImageElement | undefined
let raf = 0
let started = 0

const pick = (i: number) => { part.value = i; mode.value = PARTS[i][3] }

function frame(now: number) {
  const d = ANIMS[anim.value][1]
  const t = (((now - started) / 1000) % d + d) % d
  time.value = t
  const s = Math.sin((t / d) * 6.28)
  if (shipImg) shipImg.style.transform = `rotate(${s * (anim.value === 1 ? 7 : 1.5)}deg) translateY(${s * 4}px)`
  raf = requestAnimationFrame(frame)
}
function toggle() {
  playing.value = !playing.value
  if (playing.value) {
    started = performance.now()
    raf = requestAnimationFrame(frame)
  } else cancelAnimationFrame(raf)
}

function Parts() {
  return (
    <div class="fill col">
      <div class="pb">
        {PARTS.map(([, , name, m], i) => (
          <button key={name} class="row" aria-selected={part.value === i} onClick={() => pick(i)}>
            <span class="t">{name}</span>
            <span class="n">{m.toLowerCase()}</span>
          </button>
        ))}
      </div>
    </div>
  )
}

function Model() {
  return (
    <div class="fill col">
      <div class="ship">
        <div class="shipi">
          <img ref={(e: HTMLImageElement) => { shipImg = e }} src={image('ship.jpg')} alt="The real ship, from a game frame" />
          {PARTS.map(([x, y, name], i) => (
            <button key={name} class="hot" style={{ left: x + '%', top: y + '%' }} aria-label={name} aria-selected={part.value === i} onClick={() => pick(i)}>
              <span>{name}</span>
            </button>
          ))}
        </div>
      </div>
      <div class="levels">
        {LEVELS.map(([l, src, use], i) => (
          <button key={l} class="lv" aria-selected={level.value === i} onClick={() => { level.value = i }}>
            <div><img class={i ? 'px' : ''} src={image(src)} alt={l + ' level'} /></div>
            {l}
            <small>{use}</small>
          </button>
        ))}
      </div>
    </div>
  )
}

function Object3() {
  const t = derived(() => time.value.toFixed(2) + ' s')
  return (
    <div class="fill col">
      <div class="pb">
        <div class="sec"><span>How it's made</span></div>
        <div class="seg">
          {MODES.map((m) => <button key={m} class={mode.value === m ? 'on' : ''} onClick={() => { mode.value = m }}>{m}</button>)}
        </div>
        <p class="note">{NOTE[mode.value]}</p>
        <div class="sec"><span>Seeds</span><span>sample colours</span></div>
        <div class="seeds">
          {SEEDS.map((s) => (
            <button key={s.code} class="sd" aria-label={'Seed option ' + (s.i + 1)} aria-selected={seed.value === s.i} onClick={() => { seed.value = s.i }}>
              <img src={image('ship.jpg')} alt="" style={{ filter: `hue-rotate(${s.hue}deg) saturate(${s.i ? 1.8 : 1})` }} />
              <span>{s.code}</span>
            </button>
          ))}
        </div>
        <div class="sec" style={{ 'padding-top': '10px' }}><span>Animations</span><span>sample</span></div>
        <div>
          {ANIMS.map(([n, d], i) => (
            <button key={n} class="row" aria-selected={anim.value === i} onClick={() => { anim.value = i }}>
              <span class="t">{n}</span>
              <span class="n">{d.toFixed(1)} s</span>
            </button>
          ))}
        </div>
        <div class="f">
          <span class="l">Time</span>
          <span class="v">
            <span class="rail"><i style={{ width: playing.value ? (time.value / ANIMS[anim.value][1]) * 100 + '%' : '0' }} /></span>
            <span>{t.value}</span>
          </span>
          <button class="btn ghost" style={{ height: '18px' }} onClick={toggle}>{playing.value ? 'Stop' : 'Play'}</button>
        </div>
        <div class="sec" style={{ 'padding-top': '10px' }}><span>Take it out</span></div>
        <div style={{ display: 'flex', gap: '4px', padding: '2px 8px 6px', 'flex-wrap': 'wrap' }}>
          <button class="btn pri" onClick={() => { mode.value = 'Saved'; outNote.value = 'Made a model from this seed. Undo brings the recipe back.' }}>Make model</button>
          <button class="btn" onClick={() => { outNote.value = 'In the real editor this saves player_ship_0x3A91.glb. The mockup has no file to give.' }}>Download 3D model</button>
          <button class="btn ghost" onClick={() => go('tests')}>Test it</button>
        </div>
        <p class="note" style={{ 'padding-top': '0' }}>{outNote.value}</p>
        <div class="sec" style={{ 'padding-top': '10px' }}><span>Round trip</span></div>
        <div class="f"><span class="l">Blender</span><span class="v dim">not sent yet</span><button class="btn ghost" style={{ height: '18px' }}>Open</button></div>
        <div class="f"><span class="l">Stored size</span><span class="v">recipe only</span><span class="st seed">sample</span></div>
      </div>
      <form class="prompt" onSubmit={(e: Event) => e.preventDefault()}>
        <input aria-label="Ask about this part" placeholder="Ask about this part" />
        <button class="btn" type="button">Ask</button>
      </form>
    </div>
  )
}

export const panels: Panel[] = [
  { name: 'Parts', view: () => <Parts />, head: () => <span class="mono dim3">recipe</span> },
  {
    name: 'Model',
    view: () => <Model />,
    head: () => (
      <>
        <b>{PARTS[part.value][2]}</b>
        <span class="dim">click a part</span>
        <span class="sp" />
        <span class="mono dim3">level full</span>
      </>
    ),
  },
  { name: 'This object', view: () => <Object3 />, head: () => <span class="st live">live sandbox</span> },
]
